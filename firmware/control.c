#include "monitor.h"

const Settings defaults = {
    .gas = 1800, .light = 1200, .temperature = 30, .humidity = 75,
    .fan = 65, .red = 255, .green = 220, .blue = 165, .automatic = 1
};

bool settings_valid(Settings cfg)
{
    return cfg.gas >= 100 && cfg.gas <= 4095 && cfg.light <= 4095 &&
        cfg.temperature >= 5 && cfg.temperature <= 50 &&
        cfg.humidity >= 5 && cfg.humidity <= 100 && cfg.fan <= 100 && cfg.automatic <= 1;
}

bool high_with_hysteresis(bool previous, unsigned value, unsigned limit, unsigned margin)
{
    unsigned release = limit > margin ? limit - margin : 0;
    return previous ? value > release : value >= limit;
}

bool gas_update(GasAlarm *state, bool ready, bool valid, uint16_t adc, uint16_t limit)
{
    if (!ready || !valid) {
        state->enter_count = 0;
        state->exit_count = 0;
        return state->active;
    }
    if (state->active) {
        state->exit_count = adc <= limit - 80u ? state->exit_count + 1u : 0;
        if (state->exit_count >= 5) {
            state->active = false;
            state->exit_count = 0;
        }
    } else {
        state->enter_count = adc >= limit ? state->enter_count + 1u : 0;
        if (state->enter_count >= 5) {
            state->active = true;
            state->enter_count = 0;
        }
    }
    return state->active;
}

bool confirmed_limit(bool active, uint8_t *count, bool valid, unsigned value,
                     unsigned limit, unsigned margin, bool low)
{
    const unsigned release = low ? limit + margin : limit > margin ? limit - margin : 0;
    const bool qualifies = active ? (low ? value >= release : value <= release)
                                   : (low ? value <= limit : value >= limit);
    *count = valid && qualifies ? *count + 1u : 0u;
    if (*count < 3u) return active;
    *count = 0;
    return !active;
}
