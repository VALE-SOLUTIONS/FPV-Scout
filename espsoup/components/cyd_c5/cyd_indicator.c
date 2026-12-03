/* SPDX-License-Identifier: GPL-3.0-or-later
 * Onboard WS2812 indicator (NM-CYD-C5 GPIO27, Waveshare ESP32-C5-LCD-1.47 GPIO8) and the
 * optional Geiger click output. No RF transmitter is controlled here.
 */
#include "cyd_c5.h"
#include <stdatomic.h>
#include <stdlib.h>
#include "driver/ledc.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "esp_random.h"
#include "esp_timer.h"

#define TICK_HZ 120          /* timer rate: random flash decisions per second */
#define FLASH_TICKS 2        /* ~17 ms per flash; a flash in progress is the counter's dead time */
/* Each flash starts a tone burst on the buzzer pin for the flash's length (~17 ms): a single
 * 0.5 ms pulse was inaudible through the CYD's speaker amplifier. */
#define CLICK_HZ 2500
#define CLICK_TIMER LEDC_TIMER_0
#define CLICK_CHANNEL LEDC_CHANNEL_0
#define TEST_US 1000000LL    /* each colour of the test */

static rmt_channel_handle_t channel;
static rmt_encoder_handle_t encoder;
static esp_timer_handle_t timer;
static atomic_uint kind_now, rate_now;
static atomic_bool led_on = true, sound_on, test_requested;
/* One immutable frame per colour (index = cyd_signal_t, 0 = off), GRB wire order. On the heap:
 * static data must end below the RF dump bank, and boards without PSRAM have bytes to spare there. */
#define FRAME_SYMBOLS 25
static rmt_symbol_word_t (*frames)[FRAME_SYMBOLS];

#if CONFIG_CYD_C5_BUZZER_GPIO >= 0
static bool click_ready;
#endif
/* Square wave on (half duty) or off, pitched by signal kind so each source sounds different. */
static void click(bool on, unsigned kind) {
#if CONFIG_CYD_C5_BUZZER_GPIO >= 0
    static const uint32_t hz[CYD_SIGNAL_REMOTE_ID + 1] = {CLICK_HZ, 2500, 3300, 1800, 4200};
    if (!click_ready) return;
    if (on) ledc_set_freq(LEDC_LOW_SPEED_MODE, CLICK_TIMER, hz[kind <= CYD_SIGNAL_REMOTE_ID ? kind : 0]);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, CLICK_CHANNEL, on ? 512 : 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, CLICK_CHANNEL);
#elif CYD_HAS_CODEC
    if (on) cyd_audio_click(kind);   /* the codec plays the whole burst itself */
#else
    (void)on; (void)kind;
#endif
}
#define HAS_CLICK (CONFIG_CYD_C5_BUZZER_GPIO >= 0 || CYD_HAS_CODEC)

static atomic_uint last_kind;
static _Atomic int64_t last_at;
cyd_signal_t cyd_indicator_last_flash(int64_t *at_us) {
    *at_us = atomic_load(&last_at);
    return (cyd_signal_t)atomic_load(&last_kind);
}

static void tick(void *unused) {
    (void)unused;
    static int previous = -1;
    static int64_t test_start;
    static unsigned flash;
    const int64_t now = esp_timer_get_time();
    if (atomic_exchange(&test_requested, false)) test_start = now;
    unsigned kind = atomic_load(&kind_now), hz = atomic_load(&rate_now);
    bool led = atomic_load(&led_on);
    if (test_start) {
        const int64_t elapsed = now - test_start;
        if (elapsed < 4 * TEST_US) { kind = CYD_SIGNAL_ANALOG + (unsigned)(elapsed / TEST_US); hz = 10; led = true; }
        else test_start = 0;
    }
    if (flash) {
        if (!--flash) click(false, 0);
    } else if (kind && hz && esp_random() % TICK_HZ < hz) {   /* p = rate / 120 per tick */
        flash = FLASH_TICKS;
        atomic_store(&last_kind, kind);
        atomic_store(&last_at, now);
        if (atomic_load(&sound_on)) click(true, kind);
    }
    const int colour = led && flash ? (int)kind : 0;
    if (!channel || colour == previous) return;
    const rmt_transmit_config_t cfg = {.flags.queue_nonblocking = 1};
    if (rmt_transmit(channel, encoder, frames[colour], sizeof(*frames), &cfg) == ESP_OK) previous = colour;
}

esp_err_t cyd_indicator_init(void) {
    if (timer) return ESP_OK;
    esp_err_t err = ESP_OK;
#if CYD_PIN_LED >= 0
    /* Moderate brightness: off, yellow (analog), orange (digital), green (control), blue (Remote ID). */
    static const uint32_t grb[CYD_SIGNAL_REMOTE_ID + 1] = {0, 0x182000, 0x082000, 0x200000, 0x000028};
    if (!frames && !(frames = malloc(sizeof(grb) / sizeof(grb[0]) * sizeof(*frames)))) return ESP_ERR_NO_MEM;
    for (unsigned c = 0; c < sizeof(grb) / sizeof(grb[0]); c++) {
        for (unsigned j = 0; j < 24; j++) {
            bool bit = (grb[c] >> (23 - j)) & 1;
            frames[c][j] = (rmt_symbol_word_t){.level0 = 1, .duration0 = bit ? 8 : 4, .level1 = 0, .duration1 = bit ? 4 : 8};
        }
        frames[c][FRAME_SYMBOLS - 1] = (rmt_symbol_word_t){.duration0 = 1500, .duration1 = 1500};
    }
    const rmt_tx_channel_config_t cfg = {.gpio_num = CYD_PIN_LED, .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10000000, .mem_block_symbols = 48, .trans_queue_depth = 1};
    if ((err = rmt_new_tx_channel(&cfg, &channel)) != ESP_OK) return err;
    const rmt_copy_encoder_config_t copy = {};
    if ((err = rmt_new_copy_encoder(&copy, &encoder)) != ESP_OK) goto fail;
    if ((err = rmt_enable(channel)) != ESP_OK) goto fail;
#endif
#if CONFIG_CYD_C5_BUZZER_GPIO >= 0
    const ledc_timer_config_t click_timer = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = CLICK_TIMER, .freq_hz = CLICK_HZ, .clk_cfg = LEDC_AUTO_CLK};
    const ledc_channel_config_t click_channel = {.gpio_num = CONFIG_CYD_C5_BUZZER_GPIO, .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = CLICK_CHANNEL, .timer_sel = CLICK_TIMER, .duty = 0};
    click_ready = ledc_timer_config(&click_timer) == ESP_OK && ledc_channel_config(&click_channel) == ESP_OK;
#endif
    const esp_timer_create_args_t args = {.callback = tick, .name = "scout_led", .skip_unhandled_events = true};
    if ((err = esp_timer_create(&args, &timer)) != ESP_OK) goto disable;
    if ((err = esp_timer_start_periodic(timer, 1000000 / TICK_HZ)) == ESP_OK) return ESP_OK;
    esp_timer_delete(timer); timer = NULL;
disable:
#if CYD_PIN_LED >= 0
    rmt_disable(channel);
fail:
    if (encoder) { rmt_del_encoder(encoder); encoder = NULL; }
    rmt_del_channel(channel); channel = NULL;
#endif
    return err;
}

void cyd_indicator_signal(cyd_signal_t kind, unsigned rate_hz) {
    atomic_store(&kind_now, kind <= CYD_SIGNAL_REMOTE_ID ? kind : CYD_SIGNAL_NONE);
    atomic_store(&rate_now, rate_hz > 30 ? 30 : rate_hz);
}
void cyd_indicator_enable(bool led, bool sound) {
    atomic_store(&led_on, led);
    atomic_store(&sound_on, sound && HAS_CLICK);
}
void cyd_indicator_test(void) { if (timer) atomic_store(&test_requested, true); }
