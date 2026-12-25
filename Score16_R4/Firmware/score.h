#ifndef TASK16_SCORE_H
#define TASK16_SCORE_H

#include <stdint.h>

/* The UI and measurement interfaces share one state machine. All durations
 * use elapsed milliseconds, independent of display and serial refresh rates. */
enum { SCORE_READY, SCORE_RUN, SCORE_PAUSE, SCORE_END };
enum { SCORE_MAIN, SCORE_MENU, SCORE_TIME, SCORE_EXTRA, SCORE_CLEAR };
enum { SCORE_HISTORY = 64, SCORE_ALARM_MS = 3000, SCORE_TIMEOUT_MS = 10000 };

typedef struct {
    uint32_t remaining_ms;
    uint16_t alarm_ms, dialog_ms, note_ms;
    uint8_t points[2], fouls[2];              /* index 0 = A, 1 = B */
    uint8_t swapped, state, overtime, screen;
    uint8_t minutes, extra_minutes, edit;
    uint8_t history[SCORE_HISTORY], head, used;
    char line[22];                           /* <= 21 ASCII columns + NUL */
} Score;

void score_init(Score *s);
void score_tick(Score *s, uint32_t elapsed_ms);
void score_press(Score *s, unsigned key);     /* 1..9, one debounced press */
uint16_t score_seconds(const Score *s);
const char *score_status(const Score *s);
const char *score_message(const Score *s);

#endif
