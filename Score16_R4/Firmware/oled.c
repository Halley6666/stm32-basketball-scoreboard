/* 128x64 SSD1315 scoreboard. Original 5x7 glyphs, no external font required.
 * Controller reference: SSD1315 Rev 1.0, sec. 6.1.5 and command table.
 * Software I2C uses 8 MHz HCLK on STM32F103, PB6/PB7 open-drain. */
#include "oled.h"

#define SCL        (1UL << 6)
#define SDA        (1UL << 7)
#define RCC_EN     (*(volatile uint32_t *)0x40021018UL)
#define PB_CRL     (*(volatile uint32_t *)0x40010C00UL)
#define PB_IDR     (*(volatile uint32_t *)0x40010C08UL)
#define PB_BSRR    (*(volatile uint32_t *)0x40010C10UL)
#define HIGH(pin)  (PB_BSRR = (pin))
#define LOW(pin)   (PB_BSRR = (pin) << 16)
#define WIDTH 128U
#define PAGES 8U
#define CHUNK 24U

/* Page bytes use bit 0 at the top. This driver initializes all working
 * state explicitly, including the first mandatory full-panel transfer. */
static uint8_t frame[PAGES][WIDTH], sent[PAGES][WIDTH];
static uint8_t first[PAGES], limit[PAGES], known[PAGES], addr, initial;

#if defined(BOARD_HSE)
/* Two ordered APB reads provide setup time at the specified CPU clock. */
static void hold_bus(void)
{
    (void)PB_IDR;
    (void)PB_IDR;
}

static unsigned raise_clock(void)
{
    unsigned n;
    HIGH(SCL);
    for (n = 0U; n < 16U; ++n) {
        if (PB_IDR & SCL) return 1U;
    }
    return 0U;
}

static void stop_bus(void)
{
    LOW(SCL); hold_bus();
    LOW(SDA); hold_bus();
    (void)raise_clock(); hold_bus();
    HIGH(SDA); hold_bus();
}

static unsigned byte_out(uint8_t data)
{
    unsigned i, ack;
    for (i = 0U; i < 8U; ++i) {
        if (data & 0x80U) HIGH(SDA); else LOW(SDA);
        hold_bus();
        if (!raise_clock()) return 0U;
        hold_bus();
        LOW(SCL);
        data = (uint8_t)(data << 1);
    }
    HIGH(SDA);
    hold_bus();
    if (!raise_clock()) return 0U;
    hold_bus();
    ack = ((PB_IDR & SDA) == 0U);
    LOW(SCL);
    return ack;
}

static unsigned send_bytes(uint8_t control, const uint8_t *src, unsigned size)
{
    unsigned ok;
    HIGH(SDA); hold_bus();
    if (!raise_clock() || !(PB_IDR & SDA)) return 0U;
    LOW(SDA); hold_bus();
    LOW(SCL); hold_bus();
    ok = byte_out((uint8_t)(addr << 1)) && byte_out(control);
    while (ok && size--) ok = byte_out(*src++);
    stop_bus();
    return ok;
}

uint8_t oled_address(void)
{
    return addr;
}

uint8_t oled_init(void)
{
    static const uint8_t setup[] = {
        0xAE, 0xD5,0x80, 0xA8,0x3F, 0xD3,0x00, 0x40, 0x20,0x02,
        0xA1, 0xC8, 0xDA,0x12, 0x81,0x9F, 0xD9,0xF1, 0xDB,0x20,
        0x2E, 0xA4, 0xA6, 0x8D,0x14
    };
    unsigned i;
    RCC_EN |= (1UL << 3);
    (void)RCC_EN;
    HIGH(SCL | SDA);
    PB_CRL = (PB_CRL & 0x00FFFFFFUL) | 0x66000000UL;
    hold_bus();
    /* A reset during a previous transaction can leave SDA held low. */
    for (i = 0U; i < 9U && !(PB_IDR & SDA); ++i) {
        LOW(SCL); hold_bus();
        if (!raise_clock()) break;
        hold_bus();
    }
    stop_bus();
    initial = 1U;
    for (i = 0U; i < PAGES; ++i) first[i] = limit[i] = known[i] = 0U;
    for (addr = 0x3CU; addr <= 0x3DU; ++addr) {
        if (send_bytes(0x00U, setup, sizeof(setup))) return addr;
    }
    addr = 0U;
    return 0U;
}

void oled_poll(void)
{
    static const uint8_t on = 0xAF;
    uint8_t cmd[3];
    unsigned p, x, end;
    if (!addr) return;
    for (p = 0U; p < PAGES; ++p) {
        x = first[p];
        if (x >= limit[p]) continue;
        end = x + CHUNK;
        if (end > limit[p]) end = limit[p];
        cmd[0] = (uint8_t)(0xB0U | p);
        cmd[1] = (uint8_t)(x & 15U);
        cmd[2] = (uint8_t)(0x10U | (x >> 4));
        if (!send_bytes(0U, cmd, 3U) ||
            !send_bytes(0x40U, &frame[p][x], end-x)) {
            addr = 0U;
            return;
        }
        for (; x < end; ++x) sent[p][x] = frame[p][x];
        first[p] = (uint8_t)end;
        if (known[p] < end) known[p] = (uint8_t)end;
        return;
    }
    if (initial && known[PAGES-1U] == WIDTH) {
        if (!send_bytes(0U, &on, 1U)) addr = 0U;
        initial = 0U;
    }
}

#else
/* Proteus 9.1, OLED12864I2C on PB6 / PB7. Keep this fallback off hardware.
 * Split commands into individual transfers and use the BRR reset register.
 * A peripheral without a readable ACK must not suppress the test pattern. */
#undef LOW
#define PB_BRR    (*(volatile uint32_t *)0x40010C14UL)
#define LOW(pin)  (PB_BRR = (pin))
static uint8_t ack_address, lost_ack, white;

static void settle(void)
{
    /* Fixed edge spacing, independent of the simulated timer, at 8 MHz. */
    __asm volatile("nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n"
                   "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n"
                   "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n"
                   "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n" ::: "memory");
}
static unsigned write_octet(uint8_t v)
{
    unsigned bit, ack;
    for (bit=128u;bit;bit>>=1u) {
        if (v & bit) HIGH(SDA); else LOW(SDA);
        settle();
        HIGH(SCL); settle();
        LOW(SCL);
    }
    HIGH(SDA); settle();
    HIGH(SCL); settle();
    ack = (PB_IDR & (SCL|SDA)) == SCL;
    LOW(SCL);
    return ack;
}
static unsigned packet(uint8_t control, const uint8_t *buf, unsigned n)
{
    unsigned ok;
    HIGH(SDA); settle();
    HIGH(SCL); settle();
    LOW(SDA); settle();
    LOW(SCL); settle();
    ok = write_octet((uint8_t)(addr << 1));
    ok &= write_octet(control);
    while (n--) ok &= write_octet(*buf++);
    LOW(SDA); settle();
    HIGH(SCL); settle();
    HIGH(SDA); settle();
    if (!ok) lost_ack=1u;
    return ok;
}
static unsigned command(uint8_t op)
{
    return packet(0u, &op, 1u);
}
uint8_t oled_address(void) { return addr; }
uint8_t oled_ack(void) { return ack_address; }
uint8_t oled_nack(void) { return lost_ack; }
uint8_t oled_white(void) { return white; }
uint8_t oled_pending(void) { return initial; }
void oled_test_white(void)
{
    (void)command(0xAFu);
    (void)command(0xA5u);
    white=1u;
}
uint8_t oled_init(void)
{
    static const uint8_t init[] = {
        0xAE, 0xD5,0x80, 0xA8,0x3F, 0xD3,0x00, 0x40,
        0xA1,0xC8, 0xDA,0x12, 0x81,0xCF, 0xD9,0xF1, 0xDB,0x30,
        0xA4,0xA6, 0x8D,0x14, 0xAF
    };
    unsigned i;
    RCC_EN |= (1UL<<3);
    (void)RCC_EN;
    HIGH(SCL|SDA);
    PB_CRL=(PB_CRL & 0x00FFFFFFUL) | 0x66000000UL;
    for (i=0u; i<1000u; ++i) settle();
    /* A standalone warm-up transaction before the two probe attempts. */
    ack_address=0u;
    addr=0x3Cu;
    (void)command(0xAEu);
    if (command(0xAEu)) ack_address=addr;
    else {
        addr=0x3Du;
        (void)command(0xAEu);
        if (command(0xAEu)) ack_address=addr;
        else addr=0x3Cu;  /* Default model. Address is NOT a confirmed ACK. */
    }
    lost_ack=white=0u;
    for (i=0u; i<sizeof(init); ++i) (void)command(init[i]);
    for (i=0u; i<PAGES; ++i) first[i]=limit[i]=known[i]=0u;
    initial=1u;
    return addr;
}
void oled_poll(void)
{
    unsigned p, x, end;
    if (!addr || white) return;
    for (p=0u; p<PAGES; ++p) {
        x=first[p];
        if (x>=limit[p]) continue;
        end=x+CHUNK;
        if (end>limit[p]) end=limit[p];
        (void)command((uint8_t)(0xB0u|p));
        (void)command((uint8_t)(0x10u|(x>>4)));
        (void)command((uint8_t)(x&15u));
        (void)packet(0x40u,&frame[p][x],end-x);
        for (; x<end; ++x) sent[p][x]=frame[p][x];
        first[p]=(uint8_t)end;
        if (known[p]<end) known[p]=(uint8_t)end;
        return;
    }
    if (initial && known[PAGES-1u]==WIDTH) {
        (void)command(0xAFu);
        initial=0u;
    }
}
#endif

/* ASCII space to Z. Five columns per glyph, least significant pixel first. */
static const uint8_t glyphs[][5] = {
    {0,0,0,0,0}, {0,0,95,0,0}, {0,3,0,3,0}, {20,127,20,127,20},
    {36,42,127,42,18}, {67,35,8,98,97}, {50,77,89,34,80}, {0,0,3,0,0},
    {0,28,34,65,0}, {0,65,34,28,0}, {20,8,62,8,20}, {8,8,62,8,8},
    {0,64,48,0,0}, {8,8,8,8,8}, {0,0,96,0,0}, {64,32,28,2,1},
    {62,65,65,65,62}, {0,66,127,64,0}, {98,81,73,73,70}, {34,65,73,73,54},
    {24,20,18,127,16}, {39,69,69,69,57}, {62,73,73,73,50}, {1,97,17,9,7},
    {54,73,73,73,54}, {38,73,73,73,62}, {0,0,54,0,0}, {0,64,54,0,0},
    {8,20,34,65,0}, {20,20,20,20,20}, {0,65,34,20,8}, {2,1,81,9,6},
    {62,65,93,85,30}, {126,9,9,9,126}, {127,73,73,73,54}, {62,65,65,65,34},
    {127,65,65,65,62}, {127,73,73,73,65}, {127,9,9,9,1}, {62,65,73,73,58},
    {127,8,8,8,127}, {0,65,127,65,0}, {32,64,64,65,63}, {127,8,20,34,65},
    {127,64,64,64,64}, {127,2,12,2,127}, {127,2,12,16,127}, {62,65,65,65,62},
    {127,9,9,9,6}, {62,65,81,33,94}, {127,9,25,41,70}, {38,73,73,73,50},
    {1,1,127,1,1}, {63,64,64,64,63}, {31,32,64,32,31}, {127,32,24,32,127},
    {99,20,8,20,99}, {3,4,120,4,3}, {97,81,73,69,67}
};

static void rect(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned i, j;
    for (j = y; j < y+h; ++j) {
        uint8_t mask = (uint8_t)(1U << (j & 7U));
        for (i = x; i < x+w; ++i) frame[j >> 3][i] |= mask;
    }
}

static void letter(unsigned x, unsigned y, unsigned c, unsigned scale)
{
    unsigned i, j;
    if (c >= 'a' && c <= 'z') c -= 32U;
    if (c < ' ' || c > 'Z') c = '?';
    for (i = 0U; i < 5U; ++i) {
        uint8_t bits = glyphs[c-' '][i];
        for (j = 0U; j < 7U; ++j) {
            if (bits & (1U << j)) rect(x+scale*i, y+scale*j, scale, scale);
        }
    }
}

static void label(unsigned center, unsigned y, const char *s, unsigned max)
{
    unsigned n = 0U, x, i;
    while (n < max && s[n]) ++n;
    x = center - n*3U;
    for (i = 0U; i < n; ++i) letter(x+i*6U, y, (uint8_t)s[i], 1U);
}

static void side(unsigned x, unsigned team, unsigned score, unsigned fouls)
{
    unsigned i;
    if (score > 199U) score = 199U;
    if (fouls > 99U) fouls = 99U;
    /* Extra-large scores use 3x pixels. */
    for (i = 0U; i < 3U; ++i) {
        letter(x+36U-i*18U, 21U, '0'+score%10U, 3U);
        score /= 10U;
    }
    letter(x+8U,45U,team,1U);
    rect(x+18U,46U,1U,5U);
    letter(x+24U,45U,'F',1U);
    letter(x+31U,45U,'0'+fouls/10U,1U);
    letter(x+37U,45U,'0'+fouls%10U,1U);
}

void oled_draw(const char *status, uint16_t secs, uint8_t swapped,
               uint8_t score_a, uint8_t score_b, uint8_t fouls_a,
               uint8_t fouls_b, const char *message)
{
    unsigned p, x, minutes, seconds;
    if (!addr) return;
    for (p = 0U; p < PAGES; ++p)
        for (x = 0U; x < WIDTH; ++x) frame[p][x] = 0U;

    label(27U,4U,status ? status : "READY",8U);
    for (x = 0U; x < 54U; ++x) {
        unsigned mask = (x == 0U || x == 53U) ? 0x3FFCU : 0x7FFEU;
        frame[0][x] ^= (uint8_t)mask;
        frame[1][x] ^= (uint8_t)(mask >> 8);
    }
    minutes = (secs/60U)%100U;
    seconds = secs%60U;
    letter(65U,1U,'0'+minutes/10U,2U);
    letter(77U,1U,'0'+minutes%10U,2U);
    letter(88U,1U,':',2U);
    letter(99U,1U,'0'+seconds/10U,2U);
    letter(111U,1U,'0'+seconds%10U,2U);
    rect(0U,17U,128U,1U);
    side(swapped ? 74U : 3U,'A',score_a,fouls_a);
    side(swapped ? 3U : 74U,'B',score_b,fouls_b);
    rect(62U,26U,4U,4U);
    rect(62U,34U,4U,4U);
    rect(0U,54U,128U,1U);
    if (!message || !*message) message = "K1:GO  K9:MENU";
    label(64U,57U,message,21U);

    /* Compare with what was actually sent, even if a frame is interrupted. */
    for (p = 0U; p < PAGES; ++p) {
        unsigned l = 0U, r = WIDTH;
        while (l < known[p] && frame[p][l] == sent[p][l]) ++l;
        if (known[p] == WIDTH) {
            while (r > l && frame[p][r-1U] == sent[p][r-1U]) --r;
        }
        first[p] = (uint8_t)l;
        limit[p] = (uint8_t)r;
    }
}
