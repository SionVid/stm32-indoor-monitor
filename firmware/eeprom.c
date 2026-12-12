#include "monitor.h"

#define ADDRESS 0x50u
#define RECORD_SIZE 16u
#define SLOT_BASE 0x40u
#define MARKER 0xA7u

static int active_slot = -1;
static uint8_t sequence;

static uint8_t crc8(const uint8_t *data, unsigned length)
{
    uint8_t crc = 0;
    while (length--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (uint8_t)((crc << 1) ^ ((crc & 0x80u) ? 0x07u : 0u));
        }
    }
    return crc;
}

static bool read_slot(unsigned slot, Settings *value, uint8_t *serial)
{
    uint8_t b[RECORD_SIZE];
    if (!i2c_read(ADDRESS, (uint8_t)(SLOT_BASE + slot * RECORD_SIZE), b, sizeof b) ||
        b[0] != MARKER || b[1] != 1 || crc8(b + 1, 14) != b[15]) return false;
    *serial = b[2];
    *value = (Settings){
        .gas = (uint16_t)(b[3] | (b[4] << 8)), .light = (uint16_t)(b[5] | (b[6] << 8)),
        .temperature = b[7], .humidity = b[8], .fan = b[9],
        .red = b[10], .green = b[11], .blue = b[12], .automatic = b[13]
    };
    return settings_valid(*value);
}

bool settings_load(Settings *cfg)
{
    *cfg = defaults;
    active_slot = -1;
    sequence = 0;
    for (unsigned slot = 0; slot < 2; ++slot) {
        Settings candidate;
        uint8_t serial;
        if (!read_slot(slot, &candidate, &serial)) continue;
        uint8_t delta = (uint8_t)(serial - sequence);
        if (active_slot < 0 || (delta != 0 && delta < 128)) {
            *cfg = candidate;
            sequence = serial;
            active_slot = (int)slot;
        }
    }
    return active_slot >= 0;
}

static bool page_write(uint8_t offset, const uint8_t *bytes, unsigned count)
{
    if (!i2c_write(ADDRESS, offset, bytes, count)) return false;
    delay_us(6000);
    return true;
}

bool settings_save(Settings cfg)
{
    if (!settings_valid(cfg)) return false;
    const unsigned slot = active_slot == 0 ? 1u : 0u;
    const uint8_t base = (uint8_t)(SLOT_BASE + slot * RECORD_SIZE);
    const uint8_t commit = MARKER;
    uint8_t b[RECORD_SIZE] = {
        0, 1, (uint8_t)(sequence + 1), (uint8_t)cfg.gas, (uint8_t)(cfg.gas >> 8),
        (uint8_t)cfg.light, (uint8_t)(cfg.light >> 8), cfg.temperature, cfg.humidity,
        cfg.fan, cfg.red, cfg.green, cfg.blue, cfg.automatic, 0, 0
    };
    b[15] = crc8(b + 1, 14);
    if (!page_write(base, b, 8) || !page_write(base + 8, b + 8, 8) ||
        !page_write(base, &commit, 1)) return false;
    Settings recovered;
    uint8_t serial;
    if (!read_slot(slot, &recovered, &serial) || serial != b[2]) return false;
    active_slot = (int)slot;
    sequence = serial;
    return true;
}
