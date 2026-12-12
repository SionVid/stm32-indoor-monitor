#ifndef DASHBOARD_H
#define DASHBOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    GAS_WARMING, GAS_WAITING, GAS_READY, GAS_FAULT, GAS_ALERT
} GasViewState;

typedef enum { UI_HOME, UI_GAS, UI_LIGHT, UI_TEMP, UI_HUM, UI_PAGE_COUNT } MonitorPage;

typedef struct {
    MonitorPage page;
    GasViewState gas;
    uint16_t gas_adc, light_adc, gas_limit, light_limit;
    uint8_t temperature, humidity, temperature_limit, humidity_limit, fan;
    bool gas_valid, light_valid, dht_valid, lamp, automatic, memory_error;
    bool dark, thermal_alert, gas_saturated;
} Dashboard;

void dashboard_render(const Dashboard *view);
void dashboard_sample_gas(uint16_t adc, bool available);
void dashboard_begin(uint32_t now);
void dashboard_animate(uint32_t now);
#endif

