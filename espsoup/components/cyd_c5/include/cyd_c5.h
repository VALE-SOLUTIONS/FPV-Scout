/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Minimal display + touch driver for the RockBase NM-CYD-C5
 * (ESP32-C5-WROOM-1-N16R8, 2.8" ST7789 240x320, XPT2046 resistive touch).
 *
 * Pins (from the RockBase schematic / connections.md):
 *   shared SPI : SCK 6, MOSI 7, MISO 2
 *   LCD        : CS 23, DC 24, RST = chip EN, backlight 25
 *   touch      : CS 1 (driven as a plain GPIO, see cyd_touch_read)
 *   SD card    : CS 10 (held high, unused here)
 *   BOOT button: 28
 *
 * Everything is polled and single-threaded: call it from one task only.
 * Colours are RGB565 already byte-swapped for the wire (use CYD_RGB).
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "sdkconfig.h"

#if CONFIG_CYD_C5_BOARD_WAVESHARE_LCD147
#define CYD_W 172
#else
#define CYD_W 240
#endif
#if CONFIG_CYD_C5_BOARD_WAVESHARE_TOUCH169
#define CYD_H 280
#else
#define CYD_H 320
#endif
#define CYD_MAX_W CYD_H

bool cyd_landscape(void);
void cyd_set_landscape(bool landscape);
/* Rotated 180 degrees (board mounted the other way up); touch follows. Saved with the orientation. */
bool cyd_flipped(void);
void cyd_set_orientation(bool landscape, bool flipped);
/* The same without saving it: a view that forces an orientation for a while. */
void cyd_set_orientation_transient(bool landscape, bool flipped);
static inline int cyd_width(void) { return cyd_landscape() ? CYD_H : CYD_W; }
static inline int cyd_height(void) { return cyd_landscape() ? CYD_W : CYD_H; }

#if CONFIG_CYD_C5_BOARD_WAVESHARE_LCD147
/* Waveshare ESP32-C5-LCD-1.47 (Waveshare's examples: 172x320, X gap 34, IPS). */
#define CYD_PIN_SCK    7
#define CYD_PIN_MOSI   6
#define CYD_PIN_MISO   5      /* TF card only; the LCD has no MISO */
#define CYD_PIN_LCD_CS 23
#define CYD_PIN_LCD_DC 24
#define CYD_PIN_LCD_RST 26
#define CYD_PIN_BL     10
#define CYD_PIN_TP_CS  (-1)   /* no touch panel */
#define CYD_PIN_TP_IRQ (-1)
#define CYD_PIN_SD_CS  4
#define CYD_PIN_LED    8      /* WS2812 */
#define CYD_PIN_BOOT   28
#define CYD_LCD_X_GAP  34     /* panel columns 34..205 of the ST7789's 240 */
#define CYD_LCD_Y_GAP  0
#define CYD_LCD_INVERT 1
#elif CONFIG_CYD_C5_BOARD_WAVESHARE_TOUCH169
/* Waveshare ESP32-C5-Touch-LCD-1.69 (schematic + Waveshare BSP): 240x280 ST7789V2, IPS.
 * LCD reset is an RC on the board; touch reset is TCA9554 P1. No RGB LED, no TF card. */
#define CYD_PIN_SCK    23
#define CYD_PIN_MOSI   7
#define CYD_PIN_MISO   (-1)
#define CYD_PIN_LCD_CS 27
#define CYD_PIN_LCD_DC 24
#define CYD_PIN_LCD_RST (-1)
#define CYD_PIN_BL     26
#define CYD_PIN_TP_CS  (-1)
#define CYD_PIN_TP_IRQ 5      /* CST816S INT */
#define CYD_PIN_SD_CS  (-1)
#define CYD_PIN_LED    (-1)
#define CYD_PIN_BOOT   28
#define CYD_TOUCH_I2C  1      /* CST816S 0x15 + TCA9554 0x20 on SDA 8 / SCL 9, factory calibrated */
#define CYD_HAS_CODEC  1      /* ES8311 + NS4150B speaker: I2S MCLK 0, BCLK 1, LRCK 3, DOUT 10 */
#define CYD_PIN_I2C_SDA 8
#define CYD_PIN_I2C_SCL 9
#define CYD_LCD_X_GAP  0
#define CYD_LCD_Y_GAP  20     /* panel rows 20..299 of the ST7789's 320 */
#define CYD_LCD_INVERT 1
#else
#define CYD_PIN_SCK   6
#define CYD_PIN_MOSI  7
#define CYD_PIN_MISO  2
#define CYD_PIN_LCD_CS 23
#define CYD_PIN_LCD_DC 24
#define CYD_PIN_LCD_RST (-1)  /* tied to EN */
#define CYD_PIN_BL    25
#define CYD_PIN_TP_CS 1
#define CYD_PIN_TP_IRQ 3
#define CYD_PIN_SD_CS 10
#define CYD_PIN_LED   27
#define CYD_PIN_BOOT  28
#define CYD_LCD_X_GAP 0
#define CYD_LCD_Y_GAP 0
#define CYD_LCD_INVERT 0
#endif
#ifndef CYD_TOUCH_I2C
#define CYD_TOUCH_I2C 0
#endif
#ifndef CYD_HAS_CODEC
#define CYD_HAS_CODEC 0
#endif

/* Speaker through an audio codec (CYD_HAS_CODEC); every call is a no-op elsewhere.
 * Clips are the CYD_VOICE_* ids of cyd_voice.h or CYD_AUDIO_TONE(kind), the alert tone of a
 * signal kind (cyd_signal_t); a phrase queues behind the one playing. */
#define CYD_AUDIO_TONE(kind) (0xF0 + (kind))
bool cyd_audio_init(void);
/* Buzzer clicks (CONFIG_CYD_C5_BUZZER_GPIO): volume 0..2 lengthens each click. A no-op without a buzzer pin. */
void cyd_indicator_sound(unsigned volume);
/* Geiger click sound packs (from the AMOLED watch), on the buzzer pin and the codec alike. */
enum { CYD_CLICK_CLASSIC, CYD_CLICK_CRICKET, CYD_CLICK_SCRITCH, CYD_CLICK_WARBLE, CYD_CLICK_TICKING, CYD_CLICK_PACKS };
void cyd_click_pack(unsigned pack);
unsigned cyd_click_pack_get(void);
/* Vibration motor (CONFIG_CYD_C5_VIBRATION_GPIO): a pattern of pulses (replaces the one running), and
 * whether every Geiger flash also gives a short buzz. No-ops without a motor pin. */
void cyd_vibrate(unsigned pulses, unsigned on_ms);
void cyd_vibrate_geiger(bool on);
void cyd_vibrate_level(unsigned level);   /* strength 0 low, 1 medium, 2 high */
void cyd_audio_say(const uint8_t *clips, unsigned count);
void cyd_audio_click(unsigned kind);   /* one Geiger click, pitched by signal kind; skipped during a phrase */
void cyd_audio_volume(unsigned level);   /* 0 low, 1 medium, 2 high */
void cyd_audio_stop(void);               /* drop every queued phrase (the clip playing finishes) */

/* PWR key (Waveshare 1.69: TCA9554 P4, read over I2C): true while pressed; false on other boards. */
bool cyd_power_key(void);
/* LiPo battery (Waveshare 1.69: BQ27220 fuel gauge at I2C 0x55). True with a battery fitted:
 * state of charge 0..100 % and whether it is charging. Cached; the gauge is read at most every 5 s.
 * False on boards without a battery input. */
bool cyd_battery(int64_t now, int *percent, bool *charging);
/* Panel sleep with the backlight off (SLPIN), or awake again (SLPOUT, backlight on). */
void cyd_display_sleep(bool sleep);

/* Two colours drawn translucent at alpha 0..255 (255 = opaque, the default): their pixels blend with
 * what is already on screen. Needs the PSRAM frame buffer; without one they stay opaque. */
void cyd_translucent(uint16_t colour_a, uint16_t colour_b, unsigned alpha);

/* Screen-edge flash: a gradient from each edge inward, blended over what is on screen.
 * strength 0..255 (0 restores the edges). Needs the PSRAM frame buffer: false without one. */
bool cyd_border(uint16_t colour, unsigned strength);

/* Onboard RGB indicator, Geiger style: short flashes at random intervals averaging
 * rate_hz (0 = off, up to 30), coloured by signal kind, with a click on
 * CONFIG_CYD_C5_BUZZER_GPIO for each flash when sound is enabled. */
typedef enum {
    CYD_SIGNAL_NONE, CYD_SIGNAL_ANALOG, CYD_SIGNAL_DIGITAL, CYD_SIGNAL_CONTROL, CYD_SIGNAL_REMOTE_ID,
} cyd_signal_t;
esp_err_t cyd_indicator_init(void);
void cyd_indicator_signal(cyd_signal_t kind, unsigned rate_hz);
void cyd_indicator_enable(bool led, bool sound);
/* Shows each signal colour for one second (and clicks, if sound is on). */
void cyd_indicator_test(void);
/* The colour of the latest flash and when it started (esp_timer us; 0 = none yet),
 * whether or not the LED shows it: drives the screen-edge flash. */
cyd_signal_t cyd_indicator_last_flash(int64_t *at_us);

/* Lines per DMA band in the shared pixel buffer (CYD_MAX_W * CYD_BAND_LINES px). */
#ifndef CYD_BAND_LINES
#ifdef CONFIG_CYD_C5_BAND_LINES
#define CYD_BAND_LINES CONFIG_CYD_C5_BAND_LINES
#else
#define CYD_BAND_LINES 4
#endif
#endif

#define CYD_RGB(r, g, b) ((uint16_t)((((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)) >> 8) | \
                                     ((((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)) & 0xFF) << 8)))
static inline uint16_t cyd_rgb(unsigned r, unsigned g, unsigned b) {
    uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return (uint16_t)((c >> 8) | (c << 8));
}

#define CYD_BLACK  CYD_RGB(0, 0, 0)
#define CYD_WHITE  CYD_RGB(255, 255, 255)
#define CYD_GREY   CYD_RGB(90, 90, 90)
#define CYD_DGREY  CYD_RGB(30, 30, 38)
#define CYD_YELLOW CYD_RGB(255, 220, 0)
#define CYD_CYAN   CYD_RGB(0, 220, 255)
#define CYD_GREEN  CYD_RGB(0, 230, 90)
#define CYD_RED    CYD_RGB(255, 40, 40)
#define CYD_BLUE   CYD_RGB(40, 90, 255)

/* SPI bus, LCD, backlight, touch CS. */
esp_err_t cyd_init(void);
/* Run the SD setup after the shared SPI bus opens, before sending LCD commands. */
esp_err_t cyd_init_with_bus_hook(void (*setup)(void));
/* Re-claim the LCD/touch pads after another driver reset or rerouted them. */
void cyd_reclaim_pins(void);

void cyd_backlight(bool on);
/* Shared band buffer: CYD_MAX_W * CYD_BAND_LINES pixels, DMA capable. */
uint16_t *cyd_band(void);
/* Compose controls and an animated background in PSRAM before touching the LCD. */
bool cyd_frame_ready(void);
bool cyd_frame_begin(void);
/* Leave rows [skip_from, skip_to) on the LCD untouched. Use (0, 0) to send all rows. */
void cyd_frame_end(int skip_from, int skip_to);
/* Push w*h pixels (wire order) to the rectangle. */
void cyd_blit(int x, int y, int w, int h, const uint16_t *px);
void cyd_fill(int x, int y, int w, int h, uint16_t colour);
void cyd_hline(int x, int y, int w, uint16_t colour);
void cyd_vline(int x, int y, int h, uint16_t colour);
/* 6x8 cell font scaled by `scale`; returns the x after the text. */
int cyd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale);
int cyd_text_width(const char *s, int scale);
/* Proportional Inter text, 4-bit antialiasing, positioned at line top. */
typedef enum { CYD_FONT_SMALL, CYD_FONT_UI, CYD_FONT_TITLE, CYD_FONT_NUMBER } cyd_font_t;
int cyd_label_width(const char *text, cyd_font_t font);
void cyd_label(int x, int y, const char *text, uint16_t fg, uint16_t bg, cyd_font_t font);
/* Blend a label into a streaming video row without clearing its background. */
void cyd_label_overlay_row(uint16_t *pixels, int row_x, int row_y, int width,
                           int x, int y, const char *text, uint16_t fg, cyd_font_t font);
/* Hardware vertical scroll is not used: rotation makes it horizontal. */

/* Pen interrupt only (GPIO3): true while the screen is pressed anywhere.
 * Works without MISO (CONFIG_CYD_C5_TOUCH=n arms it at init). */
bool cyd_touch_down(void);
/* Touch: true while pressed, with calibrated screen coordinates. */
bool cyd_touch(int *x, int *y);
/* Three-target calibration, stored in NVS (namespace "cyd").  Runs when no
 * calibration is stored, when `force`, or when BOOT is held at the call. */
void cyd_touch_calibrate(bool force);
bool cyd_boot_pressed(void);
