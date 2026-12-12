#include "monitor.h"
#include "guide_tft.h"

#define REG(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define GPIO_D 0x40011400u
#define GPIO_E 0x40011800u
#define LCD_COMMAND (*(volatile uint16_t *)0x60000000u)
#define LCD_DATA (*(volatile uint16_t *)0x60020000u)
#define PANEL_WIDTH 320u
#define PANEL_HEIGHT 240u
#define BACKGROUND 0x0863u

static void gpio_mode(uint32_t port, unsigned pin, unsigned mode)
{
    unsigned shift = (pin % 8u) * 4u;
    uint32_t reg = port + 4u * (pin / 8u);
    REG(reg) = (REG(reg) & ~(15u << shift)) | (mode << shift);
}

static void wait_ms(uint32_t duration)
{
    uint32_t start = millis();
    while (millis() - start < duration) {}
}

static void reg(uint8_t command, uint8_t data)
{
    LCD_COMMAND = command;
    LCD_DATA = data;
}

static unsigned read_id(uint8_t command)
{
    LCD_COMMAND = command;
    (void)LCD_DATA;
    unsigned id = 0;
    for (unsigned i = 0; i < 3; ++i) id = (id << 8) | (LCD_DATA & 255u);
    return id;
}

static void window(unsigned x, unsigned y, unsigned width, unsigned height)
{
    unsigned right = x + width - 1u, bottom = y + height - 1u;
    LCD_COMMAND = 0x2a;
    LCD_DATA = x >> 8;
    LCD_DATA = x & 255u;
    LCD_DATA = right >> 8;
    LCD_DATA = right & 255u;
    LCD_COMMAND = 0x2b;
    LCD_DATA = y >> 8;
    LCD_DATA = y & 255u;
    LCD_DATA = bottom >> 8;
    LCD_DATA = bottom & 255u;
    LCD_COMMAND = 0x2c;
}

static unsigned panel_id, id_d3, id_04;

void guide_tft_init(void)
{
    static const uint8_t pins_d[] = {0, 1, 4, 5, 7, 8, 9, 10, 11, 14, 15};
    REG(0x40021018u) |= (1u << 5) | (1u << 6);
    REG(0x40021014u) |= 1u << 8;
    for (unsigned i = 0; i < sizeof pins_d; ++i) gpio_mode(GPIO_D, pins_d[i], 0xbu);
    for (unsigned pin = 7; pin < 16; ++pin) gpio_mode(GPIO_E, pin, 0xbu);
    REG(GPIO_D + 0x10u) = 1u << 12;
    REG(GPIO_E + 0x10u) = 1u << 17;
    gpio_mode(GPIO_D, 12, 2);
    gpio_mode(GPIO_E, 1, 2);

    // NE1, 16-bit asynchronous 8080 bus. A16 selects registers or pixel data.
    REG(0xa0000000u) = 0x00001058u;
    REG(0xa0000004u) = 0x10000401u;
    REG(0xa0000000u) |= 1;
    wait_ms(20);
    REG(GPIO_E + 0x10u) = 1u << 1;
    wait_ms(120);

    id_d3 = read_id(0xd3);
    id_04 = read_id(0x04);
    if ((id_d3 & 0xffffu) == 0x9341u) panel_id = 0x9341u;
    else if (id_04 == 0x858552u || (id_04 & 0xffffu) == 0x8552u) panel_id = 0x7789u;

    LCD_COMMAND = 0x11;
    wait_ms(120);
    reg(0x3a, 0x55);
    if (panel_id == 0x9341u) {
        reg(0x36, 0x28); // Landscape, BGR, with the panel mounted USB edge up.
        LCD_COMMAND = 0x20;
    } else {
        reg(0x36, 0x60);
        LCD_COMMAND = 0x21;
    }
    LCD_COMMAND = 0x13;
    window(0, 0, PANEL_WIDTH, PANEL_HEIGHT);
    for (unsigned i = 0; i < PANEL_WIDTH * PANEL_HEIGHT; ++i) LCD_DATA = BACKGROUND;
    LCD_COMMAND = 0x29;
    wait_ms(20);
    REG(GPIO_D + 0x10u) = 1u << 28;
}

unsigned guide_tft_id(void) { return panel_id; }

uint32_t guide_tft_readback(void)
{
    return ((id_d3 & 0xffffu) << 16) | (id_04 & 0xffffu);
}

void guide_tft_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t color)
{
    window(x, y, w, h);
    for (unsigned i = 0; i < w * h; ++i) LCD_DATA = color;
}

void guide_tft_pixels(unsigned x, unsigned y, unsigned w, unsigned h, const uint16_t *colors)
{
    window(x, y, w, h);
    for (unsigned i = 0; i < w * h; ++i) LCD_DATA = colors[i];
}
