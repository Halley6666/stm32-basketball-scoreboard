/* Score16, U1 display probe for the isolated Proteus schematic only.
 * No TIM, UART, libraries, exceptions, score code or reads of the ACK bit.
 * PB6 is a single-controller clock (push-pull). PB7 is open drain.
 * Write GPIOB ODR directly. All other PB outputs including the buzzer stay low.
 * Compile with Firmware/startup.c and Build/stm32.ld in a standalone build.
 */
#include "../Firmware/stm32.h"
#define ODR_B REG32(GPIOB+12u)
#define DATA 128u
#define CLK 64u

static void delay(unsigned t)
{
    volatile unsigned i;
    for (i=0u;i<t;++i) { __asm volatile("nop"); }
}
static void line(unsigned bits)
{
    ODR_B=bits;
    delay(3u);
}
static void send(unsigned val)
{
    unsigned mask;
    for (mask=128u; mask; mask >>= 1u) {
        unsigned d=(val & mask)?DATA:0u;
        line(d); line(d|CLK); line(d);
    }
    line(DATA); line(DATA|CLK); line(DATA);
}
static void start(unsigned mode)
{
    line(DATA|CLK); line(CLK); line(0u);
    send(0x78u); send(mode);
}
static void stop(void)
{
    line(0u); line(CLK); line(CLK|DATA);
}
static void cmd(unsigned v)
{
    start(0u); send(v); stop();
}
static void paint(unsigned all)
{
    unsigned page,x;
    for (page=0; page<8; ++page) {
        cmd(0xB0u+page); cmd(0x10u); cmd(0u);
        start(0x40u);
        for (x=0; x<128; ++x) {
            send(all || (((x>>3u)^page)&1u) ? 255u : 0u);
        }
        stop();
    }
}
int main(void)
{
    static const uint8_t setup[]={
        0xAE,0xAE,0xD5,0x80,0xA8,0x3F,0xD3,0,0x40,
        0xA1,0xC8,0xDA,0x12,0x81,0xCF,0xD9,0xF1,
        0xDB,0x30,0x8D,0x14,0xA4,0xA6,0xAF
    };
    unsigned i;
    RCC_APB2ENR |= BIT(3)|BIT(4);
    (void)RCC_APB2ENR;
    BRR(GPIOC)=BIT(13);
    gpio(GPIOC,13,OUT_2MHZ);
    ODR_B=CLK|DATA;
    gpio(GPIOB,0,OUT_2MHZ);
    gpio(GPIOB,7,6u);
    gpio(GPIOB,6,OUT_2MHZ);
    delay(18000u);
    for (;;) {
        BRR(GPIOC)=BIT(13);
        for (i=0u;i<sizeof(setup);++i) cmd(setup[i]);
        cmd(0xA5u);
        paint(1u);
        delay(520000u);
        BSRR(GPIOC)=BIT(13);
        paint(0u);
        cmd(0xA4u);
        delay(650000u);
    }
}
