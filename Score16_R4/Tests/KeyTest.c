/* Standalone Proteus key probe. Compile only this translation unit and
 * Firmware/startup.c. No match state, UART, interrupts or timer needed.
 * Reuse the display internals to draw a 3x3 bank of live GPIO readings. */
#include "../Firmware/stm32.h"
#include "../Firmware/oled.c"
static unsigned sample(void) {
    static const uint8_t pb[8]={10,11,12,13,14,15,1,5};
    unsigned v=(IDR(GPIOA)>>15)&1u;
    unsigned b=IDR(GPIOB),k;
    for (k=0;k<8;k++) {
        if (b & BIT(pb[k])) v |= BIT(k+1);
    }
    return v;
}
static void render(unsigned down,unsigned last) {
    unsigned x,k,p;
    for (p=0;p<8;p++)
        for (x=0;x<128;x++) frame[p][x]=0;
    label(31,3,"R4 KEYS",8);
    label(90,3,"LAST K",6);
    letter(111,3,last?('0'+last):'-',1);
    rect(0,13,128,1);
    for (k=0;k<9;k++) {
        unsigned y=16+(k/3)*16;
        x=2+(k%3)*42;
        letter(x+10,y,'K',2);
        letter(x+22,y,'1'+k,2);
        if (down & BIT(k)) {
            for (p=y/8;p<y/8+2;p++) {
                unsigned i;
                for (i=x;i<x+40;i++) frame[p][i]^=(p&1u)?127u:255u;
            }
        }
    }
    /* Pixel generation is independent of the simultaneous key policy. */
    for (p=0;p<8;p++) {
        unsigned l=0,r=128;
        while(l<known[p] && sent[p][l]==frame[p][l]) l++;
        if (known[p]==128) while (r>l && sent[p][r-1]==frame[p][r-1]) r--;
        first[p]=(uint8_t)l;
        limit[p]=(uint8_t)r;
    }
}
int main(void) {
    unsigned n,prev=0,last=0,started=0;
    RCC_APB2ENR|=BIT(0)|BIT(2)|BIT(3)|BIT(4);
    (void)RCC_APB2ENR;
    AFIO_MAPR=2u<<24;
    BRR(GPIOB)=1u;
    gpio(GPIOB,0,OUT_2MHZ);
    BRR(GPIOA)=BIT(15);
    BRR(GPIOB)=0xFC22u;
    gpio(GPIOA,15,IN_PULL);
    gpio(GPIOB,1,IN_PULL);gpio(GPIOB,5,IN_PULL);
    for (n=10;n<=15;n++) gpio(GPIOB,n,IN_PULL);
    BSRR(GPIOC)=BIT(13);
    gpio(GPIOC,13,OUT_2MHZ);
    (void)oled_init();
    for (;;) {
        unsigned v=sample();
        if (!started || prev!=v) {
            unsigned press=v&~prev;
            for(n=0;n<9;n++) if (press&BIT(n)) last=n+1;
            if (v) BRR(GPIOC)=BIT(13); else BSRR(GPIOC)=BIT(13);
            render(v,last);
            prev=v;
            started=1;
        }
        oled_poll();
    }
}
