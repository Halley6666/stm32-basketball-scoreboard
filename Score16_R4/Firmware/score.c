/*
 * Task 16: scoreboard rules, time and menus. No peripheral or libc calls.
 * Never exchange the underlying score records. Only the view order changes.
 */
#include "score.h"

static void show(Score *s, const char *msg)
{
    unsigned i = 0;
    while (i < sizeof(s->line) - 1U && msg[i] != '\0') {
        s->line[i] = msg[i];
        ++i;
    }
    s->line[i] = '\0';
}

static void close_dialog(Score *s)
{
    s->screen = SCORE_MAIN;
    s->dialog_ms = 0;
    s->note_ms = 0;
}

static void note(Score *s, const char *msg)
{
    close_dialog(s);
    s->note_ms = 1200;
    show(s, msg);
}

static void dialog(Score *s, uint8_t screen)
{
    s->screen = screen;
    s->note_ms = 0;
    s->dialog_ms = SCORE_TIMEOUT_MS;
    switch (screen) {
    case SCORE_MENU:
        show(s, "2SW 3MIN 4OT 5/6F 7X");
        break;
    case SCORE_TIME:
    case SCORE_EXTRA:
        show(s, screen == SCORE_TIME ? "TIME 00m 2- 3+ 1:OK" :
                                        "OT   00m 2- 3+ 1:GO");
        s->line[5] = (char)('0' + s->edit / 10U);
        s->line[6] = (char)('0' + s->edit % 10U);
        break;
    case SCORE_CLEAR:
        show(s, "CLEAR ALL? 1:YES 8:NO");
        break;
    default:
        close_dialog(s);
        break;
    }
}

static void new_match(Score *s)
{
    s->remaining_ms = (uint32_t)s->minutes * 60000U;
    s->state = SCORE_READY;
    s->alarm_ms = 0;
    s->swapped = 0;
    s->overtime = 0;
    s->points[0] = s->points[1] = 0;
    s->fouls[0] = s->fouls[1] = 0;
    s->head = s->used = 0;  /* Ignore previous history, even after wrap. */
    s->edit = 0;
    s->line[0] = '\0';
    close_dialog(s);
}

void score_init(Score *s)
{
    s->minutes = 10;
    s->extra_minutes = 1;
    new_match(s);
}

static uint16_t decrease(uint16_t value, uint32_t delta)
{
    return delta >= value ? 0U : (uint16_t)(value - delta);
}

void score_tick(Score *s, uint32_t elapsed_ms)
{
    if (!elapsed_ms) return;
    s->alarm_ms = decrease(s->alarm_ms, elapsed_ms);
    s->note_ms = decrease(s->note_ms, elapsed_ms);
    if (s->screen != SCORE_MAIN) {
        s->dialog_ms = decrease(s->dialog_ms, elapsed_ms);
        if (!s->dialog_ms) close_dialog(s);
    }
    if (s->state != SCORE_RUN) return;
    if (elapsed_ms < s->remaining_ms) {
        s->remaining_ms -= elapsed_ms;
    } else {
        /* End exactly once. Overshoot counts against the alarm duration. */
        s->alarm_ms = decrease(SCORE_ALARM_MS, elapsed_ms - s->remaining_ms);
        s->remaining_ms = 0;
        s->state = SCORE_END;
        close_dialog(s);
    }
}

/* One byte per accepted event: 0..2 = A +1/+2/+3, 3..5 = B +1/+2/+3,
 * 6/7 = A/B foul. Edits and rejected attempts are never put in history. */
static void add_event(Score *s, unsigned event)
{
    unsigned foul = event >= 6U;
    unsigned team = foul ? event - 6U : event / 3U;
    unsigned delta = foul ? 1U : event % 3U + 1U;
    uint8_t *value = foul ? &s->fouls[team] : &s->points[team];

    if (*value + delta > (foul ? 99U : 199U)) {
        note(s, foul ? "MAX 99 FOULS" : "MAX 199 POINTS");
        return;
    }
    *value = (uint8_t)(*value + delta);
    s->history[s->head] = (uint8_t)event;
    s->head = (uint8_t)((s->head + 1U) % SCORE_HISTORY);
    if (s->used < SCORE_HISTORY) ++s->used;
    if (foul) {
        note(s, team ? "FOUL B +1" : "FOUL A +1");
    } else {
        note(s, team ? "B +1   K8:UNDO" : "A +1   K8:UNDO");
        s->line[3] = (char)('0' + delta);
    }
}

static void undo(Score *s)
{
    unsigned event;
    if (!s->used) {
        note(s, "NOTHING TO UNDO");
        return;
    }
    --s->used;
    s->head = (uint8_t)((s->head + SCORE_HISTORY - 1U) % SCORE_HISTORY);
    event = s->history[s->head];
    if (event >= 6U) {
        --s->fouls[event - 6U];
        note(s, event == 6U ? "UNDO A FOUL" : "UNDO B FOUL");
    } else {
        unsigned team = event / 3U;
        unsigned delta = event % 3U + 1U;
        s->points[team] = (uint8_t)(s->points[team] - delta);
        note(s, team ? "UNDO B -1" : "UNDO A -1");
        s->line[8] = (char)('0' + delta);
    }
}

static void choose(Score *s, unsigned key)
{
    switch (key) {
    case 2:
        s->swapped ^= 1U;
        note(s, s->swapped ? "LEFT B    RIGHT A" : "LEFT A    RIGHT B");
        break;
    case 3:
        if (s->state != SCORE_READY) {
            note(s, "SET TIME IN READY");
        } else {
            s->edit = s->minutes;
            dialog(s, SCORE_TIME);
        }
        break;
    case 4:
        if (s->state != SCORE_END) {
            note(s, "OT AFTER END ONLY");
        } else {
            s->edit = s->extra_minutes;
            dialog(s, SCORE_EXTRA);
        }
        break;
    case 5:
    case 6:
        add_event(s, key + 1U);
        break;
    case 7:
        dialog(s, SCORE_CLEAR);
        break;
    default:
        break;
    }
}

static void editor(Score *s, unsigned key)
{
    if (key == 1U) {
        if (s->screen == SCORE_TIME) {
            s->minutes = s->edit;
            s->remaining_ms = (uint32_t)s->minutes * 60000U;
            note(s, "TIME SAVED");
        } else {
            s->extra_minutes = s->edit;
            s->remaining_ms = (uint32_t)s->extra_minutes * 60000U;
            s->state = SCORE_RUN;
            s->overtime = 1;
            s->alarm_ms = 0;
            note(s, "OVERTIME STARTED");
        }
    } else if (key == 2U || key == 3U) {
        unsigned max = s->screen == SCORE_TIME ? 20U : 5U;
        if (key == 2U && s->edit > 1U) --s->edit;
        if (key == 3U && s->edit < max) ++s->edit;
        dialog(s, s->screen);
    }
}

void score_press(Score *s, unsigned key)
{
    if (key < 1U || key > 9U) return;
    if (s->screen != SCORE_MAIN) {
        if (key == 8U || key == 9U) {
            note(s, "CANCELLED");
        } else if (s->screen == SCORE_MENU) {
            choose(s, key);
        } else if (s->screen == SCORE_CLEAR) {
            if (key == 1U) {
                new_match(s);
                note(s, "NEW MATCH");
            }
        } else {
            editor(s, key);
        }
        return;
    }
    if (key == 1U) {
        s->note_ms = 0;
        if (s->state == SCORE_END) {
            s->alarm_ms = 0;
        } else {
            s->state = s->state == SCORE_RUN ? SCORE_PAUSE : SCORE_RUN;
        }
    } else if (key == 8U) {
        undo(s);
    } else if (key == 9U) {
        dialog(s, SCORE_MENU);
    } else {
        /* Deliberate corrections are allowed even after the clock has ended. */
        add_event(s, key - 2U);
    }
}

uint16_t score_seconds(const Score *s)
{
    return (uint16_t)((s->remaining_ms + 999U) / 1000U);
}

const char *score_status(const Score *s)
{
    switch (s->state) {
    case SCORE_RUN:   return s->overtime ? "OT" : "RUN";
    case SCORE_PAUSE: return s->overtime ? "OT PAUSE" : "PAUSE";
    case SCORE_END:   return s->overtime ? "OT END" : "END";
    default:          return "READY";
    }
}

const char *score_message(const Score *s)
{
    if (s->screen != SCORE_MAIN || s->note_ms) return s->line;
    switch (s->state) {
    case SCORE_RUN:   return "K1:PAUSE   K9:MENU";
    case SCORE_PAUSE: return "K1:RESUME  K9:MENU";
    case SCORE_END:   return s->alarm_ms ? "K1:MUTE    K9:MENU" : "K9,4:OT    K9:MENU";
    default:          return "K1:START   K9:MENU";
    }
}
