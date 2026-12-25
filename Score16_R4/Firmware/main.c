/*
 * Task 16 | STM32F103C8T6 | TJ-56-797B
 * Board keys are active low. Proteus R4 uses active-high digital buttons.
 * PB0 controls the board's transistor. PB6 / PB7 are I2C clock / data.
 * Simulation: HSI, 8 MHz. Board: 8 MHz HSE preferred with HSI fallback.
 * UART1 9600 8N1, keys '1' through '9' or '?' to print the current screen.
 */
#include "stm32.h"
#include "score.h"
#include "oled.h"

#define RCC_CR   REG32(0x40021000u)
#define RCC_CFGR REG32(0x40021004u)
#define KEYS_B   (0xFC00u | BIT(1) | BIT(5))
#define BOUNCE_MS 25u
#define MASK 511u

static Score match;
static char queue[MASK+1u];
static uint16_t head, tail;
static uint8_t dirty_log;
static const char *clock_name;
#if !defined(BOARD_HSE)
static uint8_t timer_seen, reinit;
#endif

static const char *clock_start(void)
{
#if defined(BOARD_HSE)
    unsigned limit = 160000u;
    RCC_CR |= BIT(16);
    while (!(RCC_CR & BIT(17)) && limit) --limit;
    if (RCC_CR & BIT(17)) {
        RCC_CFGR = (RCC_CFGR & ~3u) | 1u;
        limit = 20000u;
        while ((RCC_CFGR & 12u) != 4u && limit) --limit;
        if ((RCC_CFGR & 12u) == 4u) return "HSE8";
        RCC_CFGR &= ~3u;
    }
    return "HSI8-FALLBACK";
#else
    return "HSI8-SIM";
#endif
}

static void setup(void)
{
    unsigned p;
    clock_name = clock_start();
    RCC_APB2ENR |= BIT(0)|BIT(2)|BIT(3)|BIT(4)|BIT(14);
    RCC_APB1ENR |= BIT(0)|BIT(1);
    (void)RCC_APB2ENR;
    (void)RCC_APB1ENR;
    AFIO_MAPR = 2u << 24;  /* disable JTAG, retain SWD */
    BRR(GPIOB) = BIT(0);
    gpio(GPIOB,0,OUT_2MHZ);
    BSRR(GPIOC) = BIT(13);
    gpio(GPIOC,13,OUT_2MHZ);
#if defined(BOARD_HSE)
    BSRR(GPIOA) = BIT(15) | BIT(10);
    gpio(GPIOA,15,IN_PULL);
    BSRR(GPIOB) = KEYS_B;
    for (p=1;p<=15;++p) if (KEYS_B & BIT(p)) gpio(GPIOB,p,IN_PULL);
#else
    /* The VSM logic sources drive 0 while idle and 1 when pressed.
     * Select pull-downs before changing the input modes. Keep PA10 high. */
    BRR(GPIOA) = BIT(15);
    BSRR(GPIOA) = BIT(10);
    BRR(GPIOB) = KEYS_B;
    gpio(GPIOA,15,IN_PULL);
    for (p=1;p<=15;++p) if (KEYS_B & BIT(p)) gpio(GPIOB,p,IN_PULL);
#endif
    gpio(GPIOA,9,AF_PP_2MHZ);
    gpio(GPIOA,10,IN_PULL);
    UART_BRR = 833u;
    UART_CR1 = BIT(13)|BIT(3)|BIT(2);
    PSC(TIM2) = 7999u;
    ARR(TIM2) = 65535u;
    EGR(TIM2) = 1u;
    SR(TIM2) = 0u;
    CR1(TIM2) = 1u;
}

#if defined(BOARD_HSE)
/* This is a 16-bit mask of pressed keys: bit 0 is K1. */
static uint16_t read_keys(void)
{
    uint32_t b = ~IDR(GPIOB);
    return (uint16_t)(((~IDR(GPIOA) >> 15) & 1u) | ((b >> 9) & 0x7Eu) |
                      ((b & BIT(1)) << 6) | ((b & BIT(5)) << 3));
}

/* Independent debounce filters. A held key never auto-repeats. */
static uint16_t stable, previous, since[9];
static unsigned keys_update(uint16_t now)
{
    uint16_t raw = read_keys();
    unsigned k, event = 0u;
    for (k=0;k<9;++k) {
        uint16_t m = (uint16_t)BIT(k);
        if ((raw ^ previous) & m) since[k] = now;
        else if (((raw ^ stable) & m) && (uint16_t)(now - since[k]) >= BOUNCE_MS) {
            stable ^= m;
            if (stable & m) event = k+1u;
        }
    }
    previous = raw;
    /* Ignore chords so that pressing two keys cannot confirm a clear. */
    return (raw & (raw - 1u)) ? 0u : event;
}

#else
/* The R4 schematic uses momentary logic sources. Each press is a 0->1
 * edge. A line held at boot is inhibited until released. Release filtering
 * is per pin, so a held input cannot mask the eight other buttons. */
#if defined(__clang__)
#define KEY_FN __attribute__((optnone,noinline))
#else
#define KEY_FN __attribute__((noinline))
#endif
static uint16_t held, down_mask, up_since[9];
static uint16_t sample_a, sample_b;
static uint8_t release_samples[9], last_key;
static char last_source;

static KEY_FN uint16_t read_keys(void)
{
    const uint32_t a=IDR(GPIOA);
    const uint32_t b=IDR(GPIOB);
    sample_a=(uint16_t)a;
    sample_b=(uint16_t)b;
    /* K1=PA15, K2..7=PB10..15, K8=PB1, K9=PB5. */
    return (uint16_t)(((a>>15)&1u) | ((b>>9)&0x7Eu) |
                      ((b&BIT(1))<<6) | ((b&BIT(5))<<3));
}

static KEY_FN unsigned keys_update(uint16_t now)
{
    uint16_t raw=read_keys();
    unsigned k, fresh=0u, count=0u;
    down_mask=raw;
    if (!(raw | held)) return 0u;
    for (k=0;k<9;k++) {
        uint16_t mask=(uint16_t)BIT(k);
        if (raw & mask) {
            release_samples[k]=0u;
            if (!(held & mask)) {
                held |= mask;
                fresh=k+1u;
                ++count;
            }
        } else if (held & mask) {
            if (!release_samples[k]) up_since[k]=now;
            if (release_samples[k]<64u) ++release_samples[k];
            if ((uint16_t)(now-up_since[k])>=10u ||
                (!timer_seen && release_samples[k]>=32u)) {
                held &= (uint16_t)~mask;
                release_samples[k]=0u;
            }
        }
    }
    /* Ignore simultaneous new edges. Clearing needs a separate single K1. */
    if (count != 1u) return 0u;
    if (match.screen==SCORE_CLEAR && fresh==1u && raw!=1u) return 0u;
    return fresh;
}
static KEY_FN unsigned deliver_key(unsigned key, unsigned input)
{
    if (key) last_source='K';
    else if (input) { last_source='U'; key=input; }
    else return 0;
    last_key=(uint8_t)key;
    score_press(&match,key);
    return 1u;
}

static const char *panel_message(void)
{
    if (match.state==SCORE_READY && match.screen==SCORE_MAIN && !match.note_ms)
        return "R4 K1:GO K9:MENU";
    return score_message(&match);
}
#endif

/* Three seconds at time-up. Board uses two DC bursts followed by two
 * PWM bursts, so a passive sounder can also give a clear warning.
 * The Proteus active-buzzer model uses DC for all four bursts. */
static void sound(void)
{
    static uint8_t mode;
    uint8_t next = 0u;
    uint16_t t = (uint16_t)(SCORE_ALARM_MS - match.alarm_ms);
    if (match.alarm_ms && t % 750u < 420u) {
        next = 1u;
#if defined(BOARD_HSE)
        if (t >= 1500u) next = 2u;
#endif
    }
    if (next == mode) return;
    mode = next;
    BRR(GPIOB) = BIT(0);
    gpio(GPIOB,0,OUT_2MHZ);
    CCER(TIM3) = 0u;
    CR1(TIM3) = 0u;
    if (next==1u) BSRR(GPIOB) = BIT(0);
    if (next==2u) {
        PSC(TIM3)=7u; ARR(TIM3)=499u; CCR3(TIM3)=250u;
        CCMR2(TIM3)=0x68u; EGR(TIM3)=1u;
        CCER(TIM3)=BIT(8); gpio(GPIOB,0,AF_PP_2MHZ); CR1(TIM3)=1u;
    }
}

static void put_char(char c)
{
    queue[head] = c;
    head = (uint16_t)((head+1u)&MASK);
}
static void put_text(const char *s) { while (*s) put_char(*s++); }
static void two(unsigned n)
{
    put_char((char)('0'+(n/10u)%10u));
    put_char((char)('0'+n%10u));
}
static void team(unsigned i)
{
    put_char(i ? 'B':'A');
    put_char(' ');
    put_char((char)('0'+match.points[i]/100u));
    two(match.points[i]); put_text(" F"); two(match.fouls[i]);
}

#if !defined(BOARD_HSE)
static void hex16(unsigned v)
{
    static const char hex[]="0123456789ABCDEF";
    put_char(hex[(v>>12)&15u]); put_char(hex[(v>>8)&15u]);
    put_char(hex[(v>>4)&15u]);  put_char(hex[v&15u]);
}
static KEY_FN void log_pins(void)
{
    unsigned k;
    put_text("\r\nDOWN=");
    for (k=0;k<9;k++) {
        if (down_mask & BIT(k)) put_char((char)('1'+k));
        else put_char('-');
    }
    put_text(" LAST=");
    if (last_key) { put_char(last_source); put_char((char)('0'+last_key)); }
    else put_char('-');
    put_text(" IDRA="); hex16(sample_a);
    put_text(" IDRB="); hex16(sample_b);
}
#endif

static void log_screen(void)
{
    unsigned s = score_seconds(&match);
#if defined(BOARD_HSE)
    if (((tail-head-1u)&MASK)<100u) return;
#else
    if (((tail-head-1u)&MASK)<192u) return;
#endif
    dirty_log = 0;
    put_text(score_status(&match)); put_char(' ');
    two(s/60u); put_char(':'); two(s%60u); put_text(" | ");
    team(match.swapped); put_text(" : "); team(1u-match.swapped);
    put_text(" | "); put_text(score_message(&match));
    if (match.alarm_ms) put_text(" ALARM");
#if defined(BOARD_HSE)
    put_text(" | "); put_text(oled_address()==0x3C ? "3C" : (oled_address()==0x3D ? "3D" : "--"));
#else
    put_text(timer_seen ? " | T=OK " : " | T=WAIT ");
    if (!oled_ack()) put_text("NO_ACK TX=3C");
    else {
        put_text(oled_ack()==0x3Cu ? "ACK=3C" : "ACK=3D");
        if (oled_nack()) put_text(" NACK");
    }
    put_text(" BUS=");
    put_char((IDR(GPIOB)&BIT(6))?'1':'0');
    put_char((IDR(GPIOB)&BIT(7))?'1':'0');
    if (oled_white()) put_text(" WHITE");
    else put_text(oled_pending() ? " DRAW" : " FRAME_SENT");
    log_pins();
#endif
    put_text("\r\n");
}

static unsigned serial_service(void)
{
    unsigned sr=UART_SR;
    if ((sr & BIT(7)) && tail!=head) {
        UART_DR=(uint8_t)queue[tail];
        tail=(uint16_t)((tail+1u)&MASK);
    }
    if (sr & (BIT(5)|15u)) {
        uint8_t b = (uint8_t)UART_DR;
        if (sr & 15u) return 0u;
        if (b>='1' && b<='9') return b-'0';
        if (b=='?') dirty_log=1u;
#if !defined(BOARD_HSE)
        if (b=='W' || b=='w') { oled_test_white(); dirty_log=1u; }
        if (b=='I' || b=='i') reinit=1u;
#endif
    }
    return 0u;
}

int main(void)
{
    uint16_t last, now, step, retry;
    uint32_t uptime=0u;
    unsigned key;
#if defined(BOARD_HSE)
    unsigned uart_key=0u;
#endif
    uint8_t changed=1u;
#if !defined(BOARD_HSE)
    uint8_t retry_once=1u;
#endif
    setup();
    score_init(&match);
#if defined(BOARD_HSE)
    previous=stable=read_keys();
    put_text("\r\nSCORE16  "); put_text(clock_name);
#else
    held=down_mask=read_keys();
    put_text("\r\nSCORE16 R4  "); put_text(clock_name);
#endif
    put_text("  9600 8N1\r\n1 RUN/PAUSE/OK   2/3/4 A+1/2/3   5/6/7 B+1/2/3   8 UNDO   9 MENU\r\n");
    put_text("MENU: 2 SWAP  3 TIME  4 OT  5/6 FOUL  7 CLEAR  8 BACK\r\n");
#if defined(BOARD_HSE)
    last=(uint16_t)CNT(TIM2);
    retry=(uint16_t)(last-1900u);
#else
    put_text("W ALL PIXELS ON   I REDRAW   ? STATUS\r\n");
    BRR(GPIOC)=BIT(13);
    (void)oled_init();  /* First frame never waits on TIM2 or an ACK. */
    last=(uint16_t)CNT(TIM2);
    retry=last;
#endif
    for (;;) {
        unsigned input=serial_service();
#if defined(BOARD_HSE)
        if (input) uart_key=input;
#else
        unsigned allow_event=1u;
#endif
        now=(uint16_t)CNT(TIM2);
        step=(uint16_t)(now-last);
        if (step) {
            uint16_t old_secs=score_seconds(&match);
            uint8_t old_screen=match.screen, old_state=match.state;
            uint8_t old_note=(match.note_ms!=0), old_alarm=(match.alarm_ms!=0);
#if !defined(BOARD_HSE)
            timer_seen=1u;
#endif
            uptime+=step; last=now;
            score_tick(&match,step);
#if defined(BOARD_HSE)
            key=keys_update(now);
            if (!key) { key=uart_key; uart_key=0u; }
            /* Time expiry/timeout invalidates a pending dialog key. */
            if (key && old_screen==match.screen && old_state==match.state) {
                score_press(&match,key);
                changed=1u;
            }
#else
            if (old_screen!=match.screen || old_state!=match.state) allow_event=0u;
#endif
            if (old_secs!=score_seconds(&match) || old_screen!=match.screen ||
                old_state!=match.state || old_note!=(match.note_ms!=0) ||
                old_alarm!=(match.alarm_ms!=0)) changed=1u;
#if !defined(BOARD_HSE)
        }
        key=keys_update(now);
        if (allow_event && (key || input)) {
            if (deliver_key(key,input)) changed=1u;
        }
        if (step || key || input) {
#endif
            sound();
            if (match.alarm_ms ? (uptime%250u<125u) :
#if defined(BOARD_HSE)
                match.state==SCORE_RUN || uptime%1000u<70u) BRR(GPIOC)=BIT(13);
#else
                match.state==SCORE_RUN || uptime%1000u<500u) BRR(GPIOC)=BIT(13);
#endif
            else BSRR(GPIOC)=BIT(13);
        }
#if defined(BOARD_HSE)
        if (!oled_address() && (uint16_t)(now-retry)>=2000u) {
            retry=now;
            if (oled_init()) changed=1u;
        }
#else
        if (reinit || (retry_once && !oled_white() && !oled_pending() &&
            (uint16_t)(now-retry)>=2000u && (!oled_ack() || oled_nack()))) {
            retry_once=reinit=0u;
            (void)oled_init();
            changed=1u;
        }
#endif
        if (changed) {
            changed=0u; dirty_log=1u;
            if (oled_address()) oled_draw(score_status(&match),score_seconds(&match),match.swapped,
                match.points[0],match.points[1],match.fouls[0],match.fouls[1],
#if defined(BOARD_HSE)
                score_message(&match));
#else
                panel_message());
#endif
        }
#if defined(BOARD_HSE)
        if (dirty_log) log_screen();
        if (oled_address()) oled_poll();
#else
        {
            uint8_t was_pending=oled_pending();
            oled_poll();
            if (was_pending && !oled_pending()) dirty_log=1u;
            if (dirty_log && (!oled_pending() || oled_white())) log_screen();
        }
#endif
    }
}
