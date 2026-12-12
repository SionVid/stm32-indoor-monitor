#ifndef HOME_MONITOR_H
#define HOME_MONITOR_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t gas, light;
    uint8_t temperature, humidity, fan, red, green, blue, automatic;
} Settings;
typedef struct {
    uint8_t enter_count, exit_count;
    bool active;
} GasAlarm;

extern const Settings defaults;
bool settings_valid(Settings cfg);
bool gas_update(GasAlarm *state, bool ready, bool valid, uint16_t adc, uint16_t limit);
bool high_with_hysteresis(bool previous, unsigned reading, unsigned limit, unsigned margin);

bool confirmed_limit(bool active, uint8_t *count, bool valid, unsigned value,
                     unsigned limit, unsigned margin, bool low);

void board_init(void);
uint32_t millis(void);
void delay_us(uint16_t us);
bool adc_sample(unsigned channel, uint16_t *sample);
bool temperature_read(uint8_t *temperature, uint8_t *humidity);
bool button_pressed(unsigned index);
bool uart_read(char *byte);
void uart_write(const char *str);
void uart_number(unsigned value);
void fan_write(unsigned percent);
void pwm_write(unsigned red, unsigned green, unsigned blue);
void indicator_beep(bool active);
bool i2c_write(uint8_t address, uint8_t offset, const uint8_t *bytes, unsigned count);
bool i2c_read(uint8_t address, uint8_t offset, uint8_t *bytes, unsigned count);
bool settings_load(Settings *cfg);
bool settings_save(Settings cfg);
#endif
