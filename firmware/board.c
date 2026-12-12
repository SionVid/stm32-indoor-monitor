#include "monitor.h"

#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define GPIOA 0x40010800u
#define GPIOB 0x40010c00u
#define GPIOC 0x40011000u
#define GPIOE 0x40011800u
#define TIM2(n) REG(0x40000000u + (n))
#define TIM3(n) REG(0x40000400u + (n))
#define TIM5(n) REG(0x40000c00u + (n))
#define UART1(n) REG(0x40013800u + (n))
#define UART3(n) REG(0x40004800u + (n))
#define ADC1(n) REG(0x40012400u + (n))
#define DHT_PIN 6u
#define SCL_PIN 6u
#define SDA_PIN 7u

#ifndef HC05_BAUD
#define HC05_BAUD 9600u
#endif

static volatile uint32_t ticks;
static volatile uint8_t rx_head, rx_tail;
static volatile char rx[256];
static volatile bool rx_lost;

static void mode(uint32_t port, unsigned pin, unsigned config)
{
    unsigned shift = (pin % 8u) * 4u;
    volatile uint32_t *cr = (volatile uint32_t *)(uintptr_t)(port + 4u * (pin / 8u));
    *cr = (*cr & ~(15u << shift)) | (config << shift);
}
static void pin_write(uint32_t port, unsigned pin, bool high)
{
    REG(port + 0x10u) = 1u << (high ? pin : pin + 16u);
}
static bool pin_read(uint32_t port, unsigned pin)
{
    return (REG(port + 8u) & (1u << pin)) != 0;
}

void systick_handler(void) { ++ticks; }
uint32_t millis(void) { return ticks; }

void delay_us(uint16_t us)
{
    uint16_t start = (uint16_t)TIM2(0x24);
    while ((uint16_t)(TIM2(0x24) - start) < us) {}
}

void uart3_handler(void)
{
    uint32_t flags = UART3(0);
    if (flags & 0x2fu) {
        char byte = (char)UART3(4);
        uint8_t next = (uint8_t)(rx_head + 1u);
        if ((flags & 15u) || next == rx_tail) rx_lost = true;
        else if (flags & 0x20u) { rx[rx_head] = byte; rx_head = next; }
    }
}

bool uart_read(char *byte)
{
    uint32_t state;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(state) :: "memory");
    bool available = rx_lost || rx_tail != rx_head;
    if (rx_lost) {
        rx_tail = rx_head;
        rx_lost = false;
        *byte = 0;
    } else if (available) {
        *byte = rx[rx_tail++];
    }
    __asm volatile("msr primask, %0" :: "r"(state) : "memory");
    return available;
}

static void tx(char byte)
{
    while (!(UART3(0) & 0x80u)) {}
    UART3(4) = (uint8_t)byte;
}
void uart_write(const char *str)
{
    while (*str) tx(*str++);
}
void uart_number(unsigned value)
{
    char digits[10];
    unsigned count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (count) tx(digits[--count]);
}

void board_init(void)
{
    // Keep the reset HSI clock at 8 MHz. ADC clock is PCLK2/2 = 4 MHz.
    REG(0x40021018u) |= (1u << 2) | (1u << 3) | (1u << 4) | (1u << 6) | (1u << 9);
    REG(0x4002101cu) |= (1u << 0) | (1u << 1) | (1u << 18);
    TIM2(0x28) = 7; TIM2(0x2c) = 65535;
    TIM2(0x14) = 1; TIM2(0) = 1;
    REG(0xe000e014u) = 7999; REG(0xe000e018u) = 0; REG(0xe000e010u) = 7;

    REG(0x40021018u) |= 1u | (1u << 14);
    mode(GPIOA, 0, 4);
    mode(GPIOC, 13, 4);
    pin_write(GPIOA, 8, false);
    mode(GPIOA, 8, 2);
    UART1(8) = 69;
    UART1(0x0c) = (1u << 13) | (1u << 3);
    mode(GPIOA, 9, 0xau);
    pin_write(GPIOE, DHT_PIN, true);
    mode(GPIOE, DHT_PIN, 6);
    REG(0x4002101cu) |= 1u << 3;
    TIM5(0x28) = 7;
    TIM5(0x2c) = 999;
    TIM5(0x1c) = 0x6800;
    TIM5(0x20) = 0x1000;
    TIM5(0x14) = 1;
    TIM5(0) = 0x81;
    mode(GPIOA, 3, 0xau);

    // Partial TIM3 mapping puts CH2 on PB5, and keeps CH3/4 on PB0/PB1.
    REG(0x40010004u) = (REG(0x40010004u) & ~(3u << 10)) | (2u << 10);
    TIM3(0x28) = 7;
    TIM3(0x2c) = 999;
    TIM3(0x18) = 0x6800;
    TIM3(0x1c) = 0x6868;
    TIM3(0x20) = 0x3330;
    TIM3(0x14) = 1;
    TIM3(0) = 0x81;
    mode(GPIOB, 5, 0xau);
    mode(GPIOB, 0, 0xau);
    mode(GPIOB, 1, 0xau);

    // USART3, PB10 TX and PB11 RX. Keep USART1 available for the ROM loader.
    pin_write(GPIOB, 11, true);
    mode(GPIOB, 10, 0xau); mode(GPIOB, 11, 8);
    UART3(8) = (8000000u + HC05_BAUD / 2u) / HC05_BAUD;
    UART3(0x0c) = (1u << 13) | (1u << 5) | (1u << 3) | (1u << 2);
    REG(0xe000e104u) = 1u << (39u - 32u);

    mode(GPIOC, 2, 0);
    mode(GPIOC, 5, 0);
    ADC1(0x0c) = (7u << 6) | (7u << 15);
    pin_write(GPIOB, SCL_PIN, true); mode(GPIOB, SCL_PIN, 6);
    pin_write(GPIOB, SDA_PIN, true); mode(GPIOB, SDA_PIN, 6);
    ADC1(8) = 1;
    delay_us(10);
    ADC1(8) |= (1u << 3);
    while (ADC1(8) & (1u << 3)) {}
    ADC1(8) |= (1u << 2);
    while (ADC1(8) & (1u << 2)) {}
}

void indicator_beep(bool active)
{
    pin_write(GPIOA, 8, active);
}

bool button_pressed(unsigned index)
{
    return index == 0 ? pin_read(GPIOA, 0) : pin_read(GPIOC, 13);
}

void fan_write(unsigned percent) { TIM5(0x40) = percent * 10u; }

void pwm_write(unsigned red, unsigned green, unsigned blue)
{
    TIM3(0x38) = red;
    TIM3(0x3c) = green;
    TIM3(0x40) = blue;
}

bool adc_sample(unsigned channel, uint16_t *sample)
{
    // Discard the first conversion after selecting a channel so the input settles.
    ADC1(0x34) = channel;
    unsigned sum = 0;
    for (unsigned n = 0; n < 9; ++n) {
        ADC1(8) |= 1u;
        uint16_t started = (uint16_t)TIM2(0x24);
        while (!(ADC1(0) & 2u)) {
            if ((uint16_t)(TIM2(0x24) - started) >= 1000) return false;
        }
        const unsigned reading = ADC1(0x4c) & 4095u;
        if (n != 0) sum += reading;
    }
    *sample = (uint16_t)((sum + 4u) / 8u);
    return true;
}

static bool dht_wait(bool level, uint16_t limit)
{
    uint16_t start = (uint16_t)TIM2(0x24);
    while (pin_read(GPIOE, DHT_PIN) == level) {
        if ((uint16_t)(TIM2(0x24) - start) >= limit) return false;
    }
    return true;
}
bool temperature_read(uint8_t *temperature, uint8_t *humidity)
{
    uint8_t data[5] = {0};
    pin_write(GPIOE, DHT_PIN, false);
    delay_us(19000);
    pin_write(GPIOE, DHT_PIN, true);
    if (!dht_wait(true, 90) || !dht_wait(false, 115) || !dht_wait(true, 115)) return false;
    for (unsigned n = 0; n < 40; ++n) {
        if (!dht_wait(false, 95)) return false;
        uint16_t rise = (uint16_t)TIM2(0x24);
        if (!dht_wait(true, 110)) return false;
        uint16_t width = (uint16_t)(TIM2(0x24) - rise);
        data[n / 8u] = (uint8_t)((data[n / 8u] << 1) | (width >= 48));
    }
    if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4] ||
        data[0] > 100 || data[2] > 80) return false;
    *humidity = data[0];
    *temperature = data[2];
    return true;
}

static void line(unsigned pin, bool released)
{
    pin_write(GPIOB, pin, released);
    delay_us(4);
}
static bool i2c_send(uint8_t value)
{
    for (unsigned i = 0; i < 8; ++i) {
        line(SDA_PIN, (value & 0x80u) != 0);
        line(SCL_PIN, true); line(SCL_PIN, false);
        value <<= 1;
    }
    line(SDA_PIN, true);
    line(SCL_PIN, true);
    bool ack = pin_read(GPIOB, SCL_PIN) && !pin_read(GPIOB, SDA_PIN);
    line(SCL_PIN, false);
    return ack;
}
static bool i2c_start(void)
{
    line(SDA_PIN, true); line(SCL_PIN, true);
    bool free = pin_read(GPIOB, SCL_PIN) && pin_read(GPIOB, SDA_PIN);
    if (free) {
        line(SDA_PIN, false); line(SCL_PIN, false);
    }
    return free;
}

static void i2c_stop(void)
{
    line(SDA_PIN, false); line(SCL_PIN, true); line(SDA_PIN, true);
}

bool i2c_write(uint8_t address, uint8_t offset, const uint8_t *bytes, unsigned count)
{
    if (!i2c_start()) return false;
    bool ok = i2c_send((uint8_t)(address << 1)) && i2c_send(offset);
    for (unsigned i = 0; ok && i < count; ++i) ok = i2c_send(bytes[i]);
    i2c_stop();
    return ok;
}

static uint8_t i2c_receive(bool more)
{
    uint8_t byte = 0;
    line(SDA_PIN, true);
    for (unsigned bit = 0; bit < 8; ++bit) {
        line(SCL_PIN, true);
        byte = (uint8_t)((byte << 1) | pin_read(GPIOB, SDA_PIN));
        line(SCL_PIN, false);
    }
    line(SDA_PIN, !more); line(SCL_PIN, true); line(SCL_PIN, false);
    line(SDA_PIN, true);
    return byte;
}

bool i2c_read(uint8_t address, uint8_t offset, uint8_t *bytes, unsigned count)
{
    if (!i2c_start()) return false;
    bool ok = i2c_send((uint8_t)(address << 1)) && i2c_send(offset) &&
        i2c_start() && i2c_send((uint8_t)((address << 1) | 1u));
    if (ok) {
        for (unsigned i = 0; i < count; ++i) bytes[i] = i2c_receive(i + 1u < count);
    }
    i2c_stop();
    return ok;
}
