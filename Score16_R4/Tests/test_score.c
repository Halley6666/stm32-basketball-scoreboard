/* Native unit tests, kept outside the MCU targets. Compile without -DNDEBUG.
   cc -std=c99 -Wall -Wextra -O2 -I. score.c test_score.c -o test_score */
#include "score.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifdef NDEBUG
#error Assertions must be enabled for this test.
#endif

static Score g;

static void invariants(void)
{
    assert(g.points[0] <= 199U && g.points[1] <= 199U);
    assert(g.fouls[0] <= 99U && g.fouls[1] <= 99U);
    assert(g.swapped <= 1 && g.overtime <= 1);
    assert(g.state <= SCORE_END && g.screen <= SCORE_CLEAR);
    assert(g.alarm_ms <= SCORE_ALARM_MS);
    assert(g.alarm_ms == 0U || g.state == SCORE_END);
    assert(g.used <= SCORE_HISTORY && g.head < SCORE_HISTORY);
    assert(g.minutes >= 1U && g.minutes <= 20U);
    assert(g.extra_minutes >= 1U && g.extra_minutes <= 5U);
    assert(g.remaining_ms <= 60000U * (g.overtime ? g.extra_minutes : g.minutes));
    assert((g.state == SCORE_END) == (g.remaining_ms == 0U));
    assert(score_seconds(&g) * 1000U >= g.remaining_ms);
    assert(score_seconds(&g) * 1000U - g.remaining_ms < 1000U);
    assert(strlen(score_status(&g)) <= 8U && strlen(score_message(&g)) <= 21U);
    assert((g.screen == SCORE_MAIN) == (g.dialog_ms == 0));
}

static void fresh(void)
{
    memset(&g, 0xCD, sizeof(g));    /* detect accidental BSS dependency */
    score_init(&g);
    invariants();
    assert(g.points[0] == 0 && g.points[1] == 0 && !g.used && !g.swapped);
    assert(g.state == SCORE_READY && g.remaining_ms == 600000U && !g.alarm_ms);
}

static void key(unsigned k) { score_press(&g, k); invariants(); }
static void tick(uint32_t t) { score_tick(&g, t); invariants(); }
static void keys(const char *p) { while (*p) key((unsigned)(*p++ - '0')); }
static void rep(unsigned count, unsigned k) { while (count--) key(k); }

static void test_scoring(void)
{
    unsigned i;
    fresh();
    for (i = 0; i < 20; ++i) {
        unsigned event = i % 6U;
        key(2U + event);
        assert(g.points[event / 3U] == event % 3U + 1U && g.used == 1);
        keys("92");             /* swap before undo */
        assert(g.swapped == (uint8_t)((i + 1U) & 1U));
        key(8);
        assert(g.points[0] == 0 && g.points[1] == 0 && !g.used);
    }
    keys("234567");
    assert(g.points[0] == 6 && g.points[1] == 6);
    keys("9288");
    assert(g.swapped && g.points[0] == 6 && g.points[1] == 1);
    keys("9596");
    assert(g.fouls[0] == 1 && g.fouls[1] == 1);
    keys("92888");
    assert(!g.swapped && !g.fouls[0] && !g.fouls[1] && g.points[1] == 0);
    rep(5, 8);
    assert(!g.points[0] && !g.points[1] && !g.used);
    puts("PASS  20 score/swap/undo cycles, six score keys, fouls and empty undo");
}

static void test_bounds(void)
{
    unsigned team, n;
    for (team = 0; team < 2; ++team) {
        unsigned first = 2U + team * 3U;
        fresh();
        rep(66, first + 2U);
        assert(g.points[team] == 198);
        key(first + 1U);
        assert(g.points[team] == 198);
        key(first);
        assert(g.points[team] == 199);
        key(first);
        key(8);
        assert(g.points[team] == 198);
        rep(64, 8);
        assert(g.points[team] == 9 && g.used == 0);
        for (n = 0; n < 100; n++) {
            key(9);
            key(5U + team);
        }
        assert(g.fouls[team] == 99);
        key(8);
        assert(g.fouls[team] == 98);
    }
    puts("PASS  both teams 0..199, fouls 0..99, rejected actions, rolling 64-deep undo");
}

static void test_time(void)
{
    unsigned i;
    fresh();
    key(1);
    for (i = 0; i < 599999U; ++i) tick(1);
    assert(g.remaining_ms == 1U && score_seconds(&g) == 1U && !g.alarm_ms);
    tick(1);
    assert(g.remaining_ms == 0 && g.alarm_ms == SCORE_ALARM_MS);
    tick(2999);
    assert(g.alarm_ms == 1);
    tick(1);
    assert(!g.alarm_ms && g.state == SCORE_END);
    tick(500);
    assert(!g.alarm_ms && g.state == SCORE_END);
    fresh();
    keys("14"); tick(1051); key(1);
    tick(600000U);
    assert(g.remaining_ms == 598949U && g.state == SCORE_PAUSE);
    keys("5827");
    assert(g.points[0] == 4 && g.points[1] == 3);
    key(1); tick(598000); keys("97"); tick(1000);
    assert(g.state == SCORE_END && g.screen == SCORE_MAIN && g.alarm_ms == 2949);
    key(1);
    assert(!g.alarm_ms && g.points[0] == 4 && g.points[1] == 3);
    fresh(); key(1); tick(UINT32_MAX);
    assert(g.state == SCORE_END && !g.alarm_ms);
    puts("PASS  600000 virtual 1ms ticks, 3s alarm, pause, correction, expiry during clear");
}

static void test_settings(void)
{
    fresh();
    keys("94");
    assert(g.screen == SCORE_MAIN && !g.overtime);
    keys("93");
    assert(strstr(score_message(&g), "10m"));
    rep(40, 3);
    assert(strstr(score_message(&g), "20m"));
    key(1);
    assert(g.remaining_ms == 1200000U);
    keys("93"); rep(40, 2);
    assert(strstr(score_message(&g), "01m"));
    key(8);
    assert(g.minutes == 20);
    keys("93"); rep(25,2); key(1);
    assert(g.minutes == 1 && g.remaining_ms == 60000U);
    keys("1793");
    assert(g.screen == SCORE_MAIN && g.state == SCORE_RUN);
    tick(60000);
    keys("94"); rep(8,3);
    assert(strstr(score_message(&g), "05m"));
    key(1);
    assert(g.points[1] == 3 && g.overtime && g.remaining_ms == 300000U);
    assert(!strcmp(score_status(&g), "OT") && !g.alarm_ms);
    tick(275000U); key(1);
    assert(!strcmp(score_status(&g), "OT PAUSE"));
    tick(55000U);
    assert(g.remaining_ms == 25000U);
    key(1); tick(25000U);
    assert(!strcmp(score_status(&g), "OT END") && g.points[1] == 3);
    keys("94"); rep(8,2); key(1);
    assert(g.remaining_ms == 60000U && g.overtime);
    puts("PASS  1..20 min regulation, 1..5 min overtime, editor cancel, repeat overtime");
}

static void test_clear(void)
{
    fresh();
    keys("495921"); tick(5000U);
    keys("978");
    assert(g.swapped && g.points[0] == 3 && g.fouls[0] == 1 && g.used == 2);
    keys("977"); tick(9999U);
    assert(g.screen == SCORE_CLEAR && g.points[0] == 3);
    tick(1); key(1);
    assert(g.state == SCORE_PAUSE && g.points[0] == 3 && g.remaining_ms == 585000U);
    keys("979");
    assert(g.screen == SCORE_MAIN && g.used == 2);
    keys("971");
    assert(g.state == SCORE_READY && g.remaining_ms == 600000U && !g.swapped);
    assert(!g.points[0] && !g.fouls[0] && !g.used && !g.alarm_ms);
    key(8);
    assert(!g.used && !g.points[0]);
    puts("PASS  clear confirmation by a new K1 only, cancellation, timeout and undo reset");
}

static void test_random(void)
{
    unsigned i;
    uint32_t rng = 731U;
    fresh();
    for (i = 0; i < 1000000U; ++i) {
        rng = rng * 1664525U + 1013904223U;
        if ((rng >> 24) < 165U) key((rng >> 8) % 11U);
        else tick((rng >> 6) % 2200U);
    }
    puts("PASS  1000000 deterministic mixed key/timing events, invariant checks");
}

int main(void)
{
    test_scoring();
    test_bounds();
    test_time();
    test_settings();
    test_clear();
    test_random();
    return 0;
}
