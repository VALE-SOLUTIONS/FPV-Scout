/* SPDX-License-Identifier: GPL-3.0-or-later
 * Headless FPV Scout for the NiceMCU ESP32-C5 Mini: 5.8 GHz sweep -> onboard LED (or 4 WS2812 LEDs) + buzzer.
 * Mouse-wheel encoder sets the alert threshold, the click switch mutes, holding it shows the battery.
 * Receive-only: the radio is never asked to transmit (no association, no probes, no ESP-NOW). */
#include "scout_dual.h"
#include "headless.h"
#include "battery.h"
#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <stdatomic.h>
#include <stdlib.h>

/* Header pins, see docs/headless-c5mini.md. Encoder and click plug straight onto the header;
 * their middle/second pins are driven low as ground. */
#define PIN_ENC_A 10
#define PIN_ENC_COMMON 9
#define PIN_ENC_B 8
#define PIN_CLICK 5
#define PIN_CLICK_GROUND 7
#if CONFIG_SCOUT_HEADLESS_WS2812
#define PIN_LED 0        /* JHEMCU LED (WS2812 data) */
#else
#define PIN_LED 23       /* the board's user LED */
#define LED_ON 1         /* shortcut: polarity not confirmed on the board; flip if idle shows a dark blink on a lit LED */
#endif
#define PIN_BUZZER 1     /* JHEMCU BZ- direct, board powered from 3v3: open drain, low = sound */

#define LEDS 4
#define FRAME_SYMBOLS (24*LEDS+1)
#define TICK_US 1000
#define CLICK_US 15000
#define HOLD_US 800000
#define OVERLAY_US 1500000
#define STALE_US 3000000

static atomic_uint contrast_now, threshold_now = HL_THRESHOLD_DEFAULT;
static atomic_int_least64_t swept_at;
static atomic_bool muted, settings_dirty;
#if CONFIG_SCOUT_HEADLESS_WS2812
static rmt_channel_handle_t led_channel;
static rmt_encoder_handle_t led_encoder;
static rmt_symbol_word_t *frame;
static uint32_t shown[LEDS] = {1};   /* forces the first frame out */

static void show(const uint32_t rgb[LEDS]) {
    if (!memcmp(shown, rgb, sizeof(shown)) || !frame || rmt_tx_wait_all_done(led_channel, 0) != ESP_OK) return;
    for (unsigned led = 0; led < LEDS; led++) {
        uint32_t grb = (rgb[led] >> 8 & 0xff) << 16 | (rgb[led] >> 16 & 0xff) << 8 | (rgb[led] & 0xff);
        for (unsigned j = 0; j < 24; j++) {
            bool bit = grb >> (23 - j) & 1;
            frame[24*led + j] = (rmt_symbol_word_t){.level0 = 1, .duration0 = bit ? 8 : 4, .level1 = 0, .duration1 = bit ? 4 : 8};
        }
    }
    frame[FRAME_SYMBOLS - 1] = (rmt_symbol_word_t){.duration0 = 1500, .duration1 = 1500};   /* latch */
    const rmt_transmit_config_t cfg = {.flags.queue_nonblocking = 1};
    if (rmt_transmit(led_channel, led_encoder, frame, FRAME_SYMBOLS * sizeof(*frame), &cfg) == ESP_OK)
        memcpy(shown, rgb, sizeof(shown));
}
#endif

/* 1 kHz: inputs, buzzer clicks and the LED picture. Dim colours: these sit next to your eyes. */
static void tick(void *unused) {
    (void)unused;
    static hl_encoder_t encoder;
    static int64_t pressed_at, overlay_until, battery_until, click_off, flash_off, next_click, beat_at;
    static bool was_down, held;
    static uint32_t overlay_rgb;
    const int64_t now = esp_timer_get_time();
    unsigned threshold = atomic_load(&threshold_now);
    bool beep = false;

    int step = hl_encoder_push(&encoder, gpio_get_level(PIN_ENC_A), gpio_get_level(PIN_ENC_B));
    if (step) {
        threshold = hl_clamp_threshold((int)threshold + 2*step);
        atomic_store(&threshold_now, threshold); atomic_store(&settings_dirty, true);
        overlay_until = now + OVERLAY_US; overlay_rgb = 0x000018; beep = !atomic_load(&muted);
    }
    bool down = !gpio_get_level(PIN_CLICK);
    if (down && !was_down) { pressed_at = now; held = false; }
    if (down && !held && now - pressed_at >= HOLD_US) { held = true; battery_until = now + 2*OVERLAY_US; }
    if (!down && was_down && !held && now - pressed_at > 30000) {   /* 30 ms debounce */
        bool m = !atomic_load(&muted); atomic_store(&muted, m); atomic_store(&settings_dirty, true);
        overlay_until = now + OVERLAY_US/2; overlay_rgb = m ? 0x100018 : 0x101010; beep = !m;
    }
    was_down = down;

    unsigned contrast = now - atomic_load(&swept_at) < STALE_US ? atomic_load(&contrast_now) : 0;
    unsigned rate = hl_click_rate(contrast, threshold);
    if (rate && now >= next_click) { next_click = now + 1000000 / rate; flash_off = now + 2*CLICK_US; beep = beep || !atomic_load(&muted); }
    if (beep) click_off = now + CLICK_US;
    gpio_set_level(PIN_BUZZER, now >= click_off);   /* open drain: low sinks the buzzer */
    bool low = scout_battery_valid(&scout_battery, now) && scout_battery.millivolts < HL_BATTERY_LOW_MV;
    if (now - beat_at >= 3000000) beat_at = now;
#if !CONFIG_SCOUT_HEADLESS_WS2812
    /* One LED: battery as n blinks, any setting change lit solid, a flash per signal click, else a heartbeat
     * (double when the battery is low). */
    bool lit;
    if (now < battery_until) {
        unsigned n = hl_battery_leds(scout_battery_valid(&scout_battery, now) ? scout_battery.millivolts : 0);
        int64_t phase = (now - (battery_until - 2*OVERLAY_US)) / 300000;
        lit = phase < 2*(int64_t)n && !(phase & 1);
    } else if (now < overlay_until) lit = true;
    else if (contrast >= threshold) lit = now < flash_off;
    else lit = now - beat_at < 40000 || (low && now - beat_at >= 200000 && now - beat_at < 240000);
    gpio_set_level(PIN_LED, lit ? LED_ON : !LED_ON);
    (void)overlay_rgb;
#else
    (void)flash_off;

    uint32_t rgb[LEDS] = {0};
    if (now < battery_until) {
        unsigned n = hl_battery_leds(scout_battery_valid(&scout_battery, now) ? scout_battery.millivolts : 0);
        for (unsigned i = 0; i < n; i++) rgb[i] = n == 1 ? 0x180000 : 0x001800;
    } else if (now < overlay_until) {
        unsigned n = overlay_rgb == 0x000018 ? 1 + (threshold - HL_THRESHOLD_MIN) * 3 / (HL_THRESHOLD_MAX - HL_THRESHOLD_MIN) : LEDS;
        for (unsigned i = 0; i < n; i++) rgb[i] = overlay_rgb;
    } else if (contrast >= threshold) {
        static const uint32_t ramp[LEDS] = {0x001800, 0x141400, 0x1c0800, 0x200000};   /* green -> red */
        for (unsigned i = 0, n = hl_bar(contrast, threshold); i < n; i++) rgb[i] = ramp[i];
    } else {
        /* Alive: one short blink every 3 s, red on the last LED when the battery is low. */
        if (now - beat_at < 40000) rgb[low ? LEDS - 1 : 0] = low ? 0x180000 : atomic_load(&muted) ? 0x080010 : 0x000c00;
    }
    show(rgb);
#endif
}

static void load_settings(void) {
    nvs_handle_t h;
    if (nvs_open("scout_hl", NVS_READONLY, &h) != ESP_OK) return;
    uint8_t value;
    if (nvs_get_u8(h, "threshold", &value) == ESP_OK) atomic_store(&threshold_now, hl_clamp_threshold(value));
    if (nvs_get_u8(h, "muted", &value) == ESP_OK) atomic_store(&muted, value == 1);
    nvs_close(h);
}
static void save_settings(void) {
    nvs_handle_t h;
    if (nvs_open("scout_hl", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_u8(h, "threshold", (uint8_t)atomic_load(&threshold_now)) == ESP_OK &&
        nvs_set_u8(h, "muted", atomic_load(&muted)) == ESP_OK) (void)nvs_commit(h);
    nvs_close(h);
}

static esp_err_t io_init(void) {
    const gpio_config_t inputs = {.pin_bit_mask = 1ull<<PIN_ENC_A | 1ull<<PIN_ENC_B | 1ull<<PIN_CLICK,
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    const gpio_config_t outputs = {.pin_bit_mask = 1ull<<PIN_ENC_COMMON | 1ull<<PIN_CLICK_GROUND
#if !CONFIG_SCOUT_HEADLESS_WS2812
        | 1ull<<PIN_LED
#endif
        , .mode = GPIO_MODE_OUTPUT};
    const gpio_config_t buzzer = {.pin_bit_mask = 1ull<<PIN_BUZZER, .mode = GPIO_MODE_OUTPUT_OD};
    gpio_set_level(PIN_BUZZER, 1);   /* released before it becomes an output */
    esp_err_t err = gpio_config(&inputs);
    if (!err) err = gpio_config(&outputs);
    if (!err) err = gpio_config(&buzzer);
    if (!err) err = gpio_set_drive_capability(PIN_BUZZER, GPIO_DRIVE_CAP_3);
    if (err) return err;
    gpio_set_level(PIN_ENC_COMMON, 0); gpio_set_level(PIN_CLICK_GROUND, 0);
#if CONFIG_SCOUT_HEADLESS_WS2812
    /* Heap, not static: static data must end below the RF dump bank (esp32c5_guard.ld). */
    if (!(frame = malloc(FRAME_SYMBOLS * sizeof(*frame)))) return ESP_ERR_NO_MEM;
    const rmt_tx_channel_config_t led = {.gpio_num = PIN_LED, .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10000000, .mem_block_symbols = 48, .trans_queue_depth = 1};
    const rmt_copy_encoder_config_t copy = {};
    if ((err = rmt_new_tx_channel(&led, &led_channel)) || (err = rmt_new_copy_encoder(&copy, &led_encoder)) ||
        (err = rmt_enable(led_channel))) return err;
#endif
    esp_timer_handle_t timer;
    const esp_timer_create_args_t args = {.callback = tick, .name = "scout_hl", .skip_unhandled_events = true};
    if ((err = esp_timer_create(&args, &timer))) return err;
    return esp_timer_start_periodic(timer, TICK_US);
}

void app_main(void) {
    scout_radio_init();   /* also initializes NVS */
    load_settings();
    scout_battery_init();
    ESP_ERROR_CHECK(io_init());
    scout_sweep_t sweep;
    scout_scan_init(&sweep, 5362, 5945);
    int64_t changed_at = 0;
    for (;;) {
        if (scout_scan_step(&sweep)) {
            atomic_store(&contrast_now, hl_contrast(&sweep));
            atomic_store(&swept_at, esp_timer_get_time());
        }
        const int64_t now = esp_timer_get_time();
        scout_battery_poll(now);
        if (atomic_exchange(&settings_dirty, false)) changed_at = now;
        if (changed_at && now - changed_at > 2000000) { save_settings(); changed_at = 0; }   /* once the wheel stops */
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}
