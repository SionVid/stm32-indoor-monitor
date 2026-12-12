#include "monitor.h"
#include "guide_tft.h"
#include "dashboard.h"

enum { GAS_MIN_WARMUP_MS = 180000, SAMPLE_MS = 200, DHT_MS = 3000,
       GAS_CHANNEL = 12, LIGHT_CHANNEL = 15, GAS_ADC_SATURATION = 4090 };

static Settings cfg;
static GasAlarm gas_alarm;
static uint32_t boot, dirty_at;
static uint16_t gas_adc, light_adc;
static uint8_t temperature, humidity;
static MonitorPage page;
static unsigned fan_output;
static bool lamp_output, manual_fan, manual_lamp;
static bool armed, warm_done, gas_valid, gas_saturated, light_valid, dht_valid;
static bool hot, humid, dark, dirty, eeprom_error;
static uint8_t hot_count, humid_count, dark_count;

typedef struct {
    uint16_t values[3];
    uint8_t count, next;
} AnalogFilter;

static void swap_if_greater(uint16_t *left, uint16_t *right)
{
    if (*left > *right) {
        const uint16_t temporary = *left;
        *left = *right;
        *right = temporary;
    }
}

static bool filtered_sample(unsigned channel, AnalogFilter *f, uint16_t *result)
{
    uint16_t raw;
    if (!adc_sample(channel, &raw)) {
        f->count = f->next = 0;
        return false;
    }
    f->values[f->next] = raw;
    f->next = (f->next + 1u) % 3u;
    if (f->count < 3) ++f->count;
    if (f->count < 3) {
        *result = raw;
    } else {
        uint16_t a = f->values[0], b = f->values[1], c = f->values[2];
        swap_if_greater(&a, &b);
        swap_if_greater(&b, &c);
        swap_if_greater(&a, &b);
        *result = b;
    }
    return true;
}

static void changed(void)
{
    dirty = true;
    dirty_at = millis();
}

static GasViewState gas_state(void)
{
    if (gas_alarm.active) return GAS_ALERT;
    if (!gas_valid) return GAS_FAULT;
    if (!warm_done) return GAS_WARMING;
    if (!armed) return GAS_WAITING;
    return GAS_READY;
}

static void persist(void)
{
    eeprom_error = !settings_save(cfg);
    dirty = false;
}

typedef struct { bool raw, stable, held; uint32_t changed, since; } Key;

static unsigned button_event(Key *key, bool pressed, uint32_t now)
{
    if (key->raw != pressed) { key->raw = pressed; key->changed = now; }
    if (key->stable != pressed && now - key->changed >= 25) {
        key->stable = pressed;
        if (pressed) { key->since = now; key->held = false; }
        else if (!key->held) return 1;
    }
    if (key->stable && pressed && !key->held && now - key->since >= 700) {
        key->held = true;
        return 2;
    }
    return 0;
}

static unsigned adjust(unsigned value, int step, unsigned minimum, unsigned maximum)
{
    int next = (int)value + step;
    if (next < (int)minimum) return minimum;
    return next > (int)maximum ? maximum : (unsigned)next;
}

static void keys(uint32_t now)
{
    static Key buttons[2];
    unsigned select = button_event(&buttons[0], button_pressed(0), now);
    unsigned edit = button_event(&buttons[1], button_pressed(1), now);
    if (select == 2) page = (page + 1u) % UI_PAGE_COUNT;
    else if (select == 1 && page != UI_HOME) page = UI_HOME;
    else if (select == 1) { cfg.automatic ^= 1u; changed(); }

    if (!edit) return;
    int direction = edit == 1 ? 1 : -1;
    switch (page) {
    case UI_GAS: cfg.gas = (uint16_t)adjust(cfg.gas, 50 * direction, 100, 4095); break;
    case UI_LIGHT: cfg.light = (uint16_t)adjust(cfg.light, 50 * direction, 0, 4095); break;
    case UI_TEMP: cfg.temperature = (uint8_t)adjust(cfg.temperature, direction, 5, 50); break;
    case UI_HUM: cfg.humidity = (uint8_t)adjust(cfg.humidity, direction, 5, 100); break;
    default:
        if (edit == 2 && warm_done && gas_valid && !armed) { armed = true; return; }
        if (!cfg.automatic && edit == 1) manual_fan = !manual_fan;
        if (!cfg.automatic && edit == 2) manual_lamp = !manual_lamp;
        return;
    }
    changed();
}

static void sample(void)
{
    static AnalogFilter gas_filter, light_filter;
    const bool gas_read = filtered_sample(GAS_CHANNEL, &gas_filter, &gas_adc);
    gas_saturated = gas_read && gas_adc >= GAS_ADC_SATURATION;
    gas_valid = gas_read && gas_adc > 2 && !gas_saturated;
    dashboard_sample_gas(gas_adc, gas_valid || gas_saturated);
    light_valid = filtered_sample(LIGHT_CHANNEL, &light_filter, &light_adc);
    dark = confirmed_limit(dark, &dark_count, light_valid, light_adc, cfg.light, 80, true);
    (void)gas_update(&gas_alarm, armed, gas_valid, gas_adc, cfg.gas);
}

static void output(uint32_t now)
{
    const bool environment_alert = hot || humid;
    const bool audible = gas_alarm.active || environment_alert;
    const bool blink = (now % 800u) < 240u;
    const bool fan_requested = cfg.automatic ? hot || humid : manual_fan;
    // The attached laboratory fan is an ordinary load. Inhibit it on confirmed gas alert.
    fan_output = !gas_alarm.active && fan_requested ? 65u : 0u;
    unsigned r = 0, g = 0, b = 0;
    if (gas_alarm.active) {
        if (blink) r = 255;
    } else if (environment_alert) {
        if (blink) { r = 255; g = 115; }
    } else if (cfg.automatic) {
        g = 110;
    } else if (manual_lamp) {
        r = cfg.red;
        g = cfg.green;
        b = cfg.blue;
    }
    lamp_output = !audible && (cfg.automatic || manual_lamp);
    fan_write(fan_output);
    indicator_beep(audible && blink);
    pwm_write(r * 1000u / 255u, g * 1000u / 255u, b * 1000u / 255u);
}

static void screen(void)
{
    const Dashboard view = {
        .page = page, .gas = gas_state(), .gas_adc = gas_adc, .light_adc = light_adc,
        .gas_limit = cfg.gas, .light_limit = cfg.light, .temperature = temperature,
        .humidity = humidity, .temperature_limit = cfg.temperature, .humidity_limit = cfg.humidity,
        .fan = (uint8_t)fan_output, .gas_valid = gas_valid, .light_valid = light_valid,
        .dht_valid = dht_valid, .lamp = lamp_output,
        .automatic = cfg.automatic, .memory_error = eeprom_error,
        .dark = dark && light_valid, .thermal_alert = hot || humid, .gas_saturated = gas_saturated
    };
    dashboard_render(&view);
}

int main(void)
{
    board_init();
    boot = millis();
    (void)settings_load(&cfg);
    guide_tft_init();
    dashboard_begin(millis());
    screen();
    uint32_t analog_at = millis(), digital_at = boot, draw_at = boot, motion_at = boot;
    for (;;) {
        uint32_t now = millis();
        if (now - boot >= GAS_MIN_WARMUP_MS) warm_done = true;
        const MonitorPage previous_page = page;
        keys(now);
        if (now - analog_at >= SAMPLE_MS) { analog_at = now; sample(); }
        if (now - digital_at >= DHT_MS) {
            digital_at = now;
            dht_valid = temperature_read(&temperature, &humidity);
            hot = confirmed_limit(hot, &hot_count, dht_valid, temperature, cfg.temperature, 2, false);
            humid = confirmed_limit(humid, &humid_count, dht_valid, humidity, cfg.humidity, 5, false);
        }
        output(now);
        if (dirty && now - dirty_at >= 1500) persist();
        if (now - draw_at >= 200 || page != previous_page) { draw_at = now; screen(); }
        if (now - motion_at >= 16) { motion_at = now; dashboard_animate(now); }
        __asm volatile("wfi");
    }
}

