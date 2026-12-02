/* Headless C5 Mini logic: encoder decoding, contrast, LED bar, click rate, battery LEDs. */
#include <assert.h>
#include <stdio.h>
#include "../espsoup/main/scout_dual/headless.h"

static int turn(hl_encoder_t *e, const unsigned (*seq)[2], unsigned n) {
    int steps = 0;
    for (unsigned i = 0; i < n; i++) steps += hl_encoder_push(e, seq[i][0], seq[i][1]);
    return steps;
}
int main(void) {
    /* One full Gray cycle each way from rest (A,B) = (1,1): pull-ups idle high. */
    const unsigned cw[][2] = {{1,1},{0,1},{0,0},{1,0},{1,1}}, ccw[][2] = {{1,1},{1,0},{0,0},{0,1},{1,1}};
    hl_encoder_t e = {.last = 3};
    assert(turn(&e, cw, 5) == 2 && turn(&e, ccw, 5) == -2);        /* half-cycle detents: two steps per cycle */
    const unsigned bounce[][2] = {{0,1},{1,1},{0,1},{1,1},{0,1},{0,0}};   /* contact chatter, then one real detent */
    assert(turn(&e, bounce, 6) == 1);
    const unsigned jump[][2] = {{0,0},{1,1},{0,0}};                /* impossible double moves count nothing */
    e = (hl_encoder_t){.last = 3}; assert(turn(&e, jump, 3) == 0);

    scout_sweep_t s = {.low = 5362, .high = 5945};
    for (unsigned i = 0; i < SCOUT_BINS; i++) s.level[i] = -90;
    assert(hl_contrast(&s) == 0);
    s.level[40] = -70; assert(hl_contrast(&s) == 20);
    memset(s.level, SCOUT_MISSING, sizeof(s.level)); s.level[3] = -50;
    assert(hl_contrast(&s) == 0);                                   /* too few bins for a floor */

    assert(hl_bar(9, 10) == 0 && hl_bar(10, 10) == 1 && hl_bar(15, 10) == 1 && hl_bar(16, 10) == 2 && hl_bar(60, 10) == 4);
    assert(hl_click_rate(9, 10) == 0 && hl_click_rate(10, 10) == 2 && hl_click_rate(34, 10) == 30 && hl_click_rate(90, 10) == 30);
    for (unsigned c = 10; c < 40; c++) assert(hl_click_rate(c + 1, 10) >= hl_click_rate(c, 10));

    assert(hl_battery_leds(3000) == 0 && hl_battery_leds(3301) == 1 && hl_battery_leds(3720) == 2 && hl_battery_leds(4149) == 3);
    assert(hl_battery_leds(4150) == 4 && hl_battery_leds(4200) == 4);
    assert(hl_clamp_threshold(2) == HL_THRESHOLD_MIN && hl_clamp_threshold(31) == HL_THRESHOLD_MAX && hl_clamp_threshold(12) == 12);
    puts("headless: encoder, contrast, LED bar, click rate and battery passed");
}
