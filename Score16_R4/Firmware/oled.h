#ifndef SCORE16_OLED_H
#define SCORE16_OLED_H
#include <stdint.h>

/* SSD1315 128x64, 3.3 V, PB6 SCL and PB7 SDA. Both need pull-ups.
 * Call once the panel has had time to power up. On hardware a 0 means
 * no ACK. In simulation this returns the selected 7-bit write address.
 * Check oled_ack() separately to distinguish a probe from a fallback. */
uint8_t oled_init(void);
uint8_t oled_address(void);
#if !defined(BOARD_HSE)
uint8_t oled_ack(void);
uint8_t oled_nack(void);
uint8_t oled_pending(void);
uint8_t oled_white(void);
void oled_test_white(void);
#endif

/* Build the next frame on state changes. Pass remaining whole seconds,
 * A/B scores 0..199, A/B fouls 0..99, and up to 21 ASCII characters.
 * Do not call these functions from the timer interrupt. */
void oled_draw(const char *status, uint16_t secs, uint8_t swapped,
               uint8_t score_a, uint8_t score_b, uint8_t fouls_a,
               uint8_t fouls_b, const char *message);

/* Send one small piece per foreground loop; missing panels do not block. */
void oled_poll(void);
#endif
