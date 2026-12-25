#ifndef SCORE16_STM32_H
#define SCORE16_STM32_H

#include <stdint.h>

/* STM32F103C8. HCLK, APB1 and APB2 are all 8 MHz. */
#define REG32(addr)   (*(volatile uint32_t *)(addr))
#define BIT(n)        (1u << (n))
#define RCC_APB2ENR   REG32(0x40021018u)
#define RCC_APB1ENR   REG32(0x4002101cu)
#define AFIO_MAPR     REG32(0x40010004u)
#define SCB_VTOR      REG32(0xe000ed08u)
#define GPIOA         0x40010800u
#define GPIOB         0x40010c00u
#define GPIOC         0x40011000u
#define IDR(port)     REG32((port) + 0x08u)
#define BSRR(port)    REG32((port) + 0x10u)
#define BRR(port)     REG32((port) + 0x14u)

#define UART_SR       REG32(0x40013800u)
#define UART_DR       REG32(0x40013804u)
#define UART_BRR      REG32(0x40013808u)
#define UART_CR1      REG32(0x4001380cu)

#define TIM2          0x40000000u
#define TIM3          0x40000400u
#define CR1(t)        REG32((t) + 0x00u)
#define SR(t)         REG32((t) + 0x10u)
#define EGR(t)        REG32((t) + 0x14u)
#define CCMR2(t)      REG32((t) + 0x1cu)
#define CCER(t)       REG32((t) + 0x20u)
#define CNT(t)        REG32((t) + 0x24u)
#define PSC(t)        REG32((t) + 0x28u)
#define ARR(t)        REG32((t) + 0x2cu)
#define CCR3(t)       REG32((t) + 0x3cu)

enum { IN_PULL = 8u, OUT_2MHZ = 2u, AF_PP_2MHZ = 10u };

static inline void gpio(uint32_t port, unsigned pin, unsigned cfg)
{
    volatile uint32_t *cr = (volatile uint32_t *)(port + ((pin >> 3u) << 2u));
    unsigned shift = (pin & 7u) << 2u;
    *cr = (*cr & ~(15u << shift)) | (cfg << shift);
}

#endif
