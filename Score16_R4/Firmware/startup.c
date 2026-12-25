/* Minimal C vector table for both applications. No vendor startup file. */
#include "stm32.h"

#define INITIAL_SP 0x20002800u
extern int main(void);

void Reset_Handler(void);

void Default_Handler(void)
{
    /* Leave PB0 quiet if an unexpected exception occurs. */
    if (RCC_APB2ENR & BIT(3)) {
        BRR(GPIOB) = BIT(0);
        gpio(GPIOB,0,OUT_2MHZ);
    }
    for (;;) { }
}

#define H(f) ((uintptr_t)(f))
#define F H(Default_Handler)
#define F8 F,F,F,F,F,F,F,F
__attribute__((section("RESET"), used, aligned(256)))
const uintptr_t vectors[] = {
    INITIAL_SP, H(Reset_Handler), F, F, F, F, F, 0, 0, 0, 0, F, F, 0, F, F,
    F8, F8, F8, F8, F8, F, F, F
};

#if defined(__ARMCC_VERSION)
/* Keil AC6 MicroLIB startup copies initialized data and clears ZI. */
__asm(".global __initial_sp\n.equ __initial_sp, 0x20002800\n");
extern void __main(void) __attribute__((noreturn));
#else
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;
#endif

void Reset_Handler(void)
{
    SCB_VTOR = 0x08000000u;
#if defined(__ARMCC_VERSION)
    __main();
#else
    const uint32_t *src = &_sidata;
    volatile uint32_t *dst = &_sdata;
    while (dst < &_edata) *dst++ = *src++;
    dst = &_sbss;
    while (dst < &_ebss) *dst++ = 0u;
    (void)main();
    for (;;) { }
#endif
}
