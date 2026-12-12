#include <stdint.h>

extern uint32_t _stack_top, _data_start, _data_end, _data_load, _bss_start, _bss_end;
int main(void);
void systick_handler(void);
void uart3_handler(void);

static void fault_handler(void)
{
    for (;;) __asm volatile ("wfi");
}

void reset_handler(void)
{
    uint32_t *load = &_data_load;
    for (uint32_t *out = &_data_start; out < &_data_end;) *out++ = *load++;
    for (uint32_t *out = &_bss_start; out < &_bss_end;) *out++ = 0;
    main();
    fault_handler();
}

__attribute__((section(".vectors"), used))
static const uintptr_t vectors[56] = {
    (uintptr_t)&_stack_top, (uintptr_t)reset_handler,
    (uintptr_t)fault_handler, (uintptr_t)fault_handler, (uintptr_t)fault_handler,
    (uintptr_t)fault_handler, (uintptr_t)fault_handler, 0, 0, 0, 0,
    (uintptr_t)fault_handler, (uintptr_t)fault_handler, 0,
    (uintptr_t)fault_handler, (uintptr_t)systick_handler,
    [16 + 39] = (uintptr_t)uart3_handler
};

