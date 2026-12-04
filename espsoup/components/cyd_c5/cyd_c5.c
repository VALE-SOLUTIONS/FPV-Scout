/* SPDX-License-Identifier: GPL-3.0-or-later
 * RockBase NM-CYD-C5 display + touch driver (see cyd_c5.h). */
#include "cyd_c5.h"
#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "cyd_font.h"
#include "cyd_board.h"

#ifndef CONFIG_CYD_C5_TOUCH
#define CONFIG_CYD_C5_TOUCH 0            /* Kconfig leaves a disabled bool undefined */
#endif
#ifndef CYD_LCD_HZ
#define CYD_LCD_HZ (40 * 1000 * 1000)
#endif
#define CYD_TP_HZ (2 * 1000 * 1000)
#define CYD_MAX_XFER (CYD_MAX_W * CYD_BAND_LINES * 2)

static spi_device_handle_t lcd_dev, tp_dev;
/* Heap, not BSS: ESPsoup's static sections must end below its RF dump bank. */
static uint16_t *band_buf;
static uint16_t *frame_buf;
static bool frame_open;
static bool bus_up;
static bool bl_on;
static bool display_landscape, display_flipped;

typedef struct { int16_t a0, a1, b0, b1; uint8_t swap, valid; } cyd_cal_t;
static cyd_cal_t cal;

uint16_t *cyd_band(void) { return band_buf; }

static esp_err_t bus_open(void) {
    spi_bus_config_t bus = {
#if CONFIG_CYD_C5_TOUCH
        .miso_io_num = CYD_PIN_MISO,
#else
        .miso_io_num = -1,                  /* GPIO2 stays with its other owner */
#endif
        .sclk_io_num = CYD_PIN_SCK, .mosi_io_num = CYD_PIN_MOSI,
        .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = CYD_MAX_XFER + 16,
    };
    esp_err_t e = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (e != ESP_OK) return e;
    spi_device_interface_config_t lcd = {
        .clock_speed_hz = CYD_LCD_HZ, .mode = 0, .spics_io_num = CYD_PIN_LCD_CS, .queue_size = 1,
    };
    if ((e = spi_bus_add_device(SPI2_HOST, &lcd, &lcd_dev)) != ESP_OK) return e;
    spi_device_interface_config_t tp = {
        .clock_speed_hz = CYD_TP_HZ, .mode = 0, .spics_io_num = -1, .queue_size = 1,
    };
    if ((e = spi_bus_add_device(SPI2_HOST, &tp, &tp_dev)) != ESP_OK) return e;
    bus_up = true;
#if !CONFIG_CYD_C5_TOUCH && CYD_PIN_TP_CS >= 0
    /* No MISO: coordinates are unreadable, but a write-only "power down,
     * pen interrupt on" command (PD1:0 = 00) arms TP_IRQ for cyd_touch_down(). */
    spi_transaction_t arm = { .length = 24, .flags = SPI_TRANS_USE_TXDATA, .tx_data = {0x90, 0, 0} };
    gpio_set_level(CYD_PIN_TP_CS, 0);
    spi_device_polling_transmit(tp_dev, &arm);
    gpio_set_level(CYD_PIN_TP_CS, 1);
    gpio_reset_pin(CYD_PIN_TP_IRQ);
    gpio_set_direction(CYD_PIN_TP_IRQ, GPIO_MODE_INPUT);
    gpio_set_pull_mode(CYD_PIN_TP_IRQ, GPIO_PULLUP_ONLY);
#endif
    return ESP_OK;
}

#if CYD_TOUCH_I2C
/* CST816S: its INT only pulses, so "down" is the finger count read over I2C. */
static i2c_master_dev_handle_t cst_dev, exio_dev, gauge_dev;
i2c_master_bus_handle_t cyd_i2c_bus;
void cyd_speaker_amp(bool on) {
    const uint8_t out[2] = {0x01, on ? 0x03 : 0x02};   /* output register: P1 touch reset high, P0 amp */
    if (exio_dev) i2c_master_transmit(exio_dev, out, 2, 20);
}
static bool cst_read(int *x, int *y) {
    uint8_t reg = 0x02, d[5];
    if (!cst_dev || i2c_master_transmit_receive(cst_dev, &reg, 1, d, sizeof(d), 20) != ESP_OK) return false;
    *x = ((d[1] & 0x0F) << 8) | d[2];
    *y = ((d[3] & 0x0F) << 8) | d[4];
    return (d[0] & 0x0F) != 0;
}
static void touch_i2c_init(void) {
    i2c_master_bus_config_t bus = { .i2c_port = -1, .sda_io_num = CYD_PIN_I2C_SDA, .scl_io_num = CYD_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true };
    i2c_master_bus_handle_t h;
    if (i2c_new_master_bus(&bus, &h) != ESP_OK) { printf("SCOUT touch I2C bus failed\n"); return; }
    cyd_i2c_bus = h;
    i2c_master_dev_handle_t exio;
    i2c_device_config_t cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x20, .scl_speed_hz = 400000 };
    if (i2c_master_bus_add_device(h, &cfg, &exio) == ESP_OK) {
        exio_dev = exio;
        /* TCA9554: P0 speaker amp off, P1 touch reset; pulse the reset low, then release. */
        const uint8_t low[2] = {0x01, 0x00}, high[2] = {0x01, 0x02}, dir[2] = {0x03, 0xFC};
        i2c_master_transmit(exio, low, 2, 20);
        i2c_master_transmit(exio, dir, 2, 20);
        vTaskDelay(pdMS_TO_TICKS(20));
        i2c_master_transmit(exio, high, 2, 20);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    cfg.device_address = 0x55;   /* BQ27220 fuel gauge (only the 1.69 has CYD_TOUCH_I2C) */
    cfg.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(h, &cfg, &gauge_dev) != ESP_OK) gauge_dev = NULL;
    cfg.scl_speed_hz = 400000;
    cfg.device_address = 0x15;
    if (i2c_master_bus_add_device(h, &cfg, &cst_dev) != ESP_OK) { cst_dev = NULL; return; }
    const uint8_t no_sleep[2] = {0xFE, 0x01};   /* DisAutoSleep: an asleep CST816S NACKs every read */
    if (i2c_master_transmit(cst_dev, no_sleep, 2, 20) != ESP_OK) printf("SCOUT touch controller not answering\n");
}
bool cyd_touch_down(void) { int x, y; return cst_read(&x, &y); }
bool cyd_power_key(void) {
    uint8_t reg = 0x00, in = 0xFF;   /* TCA9554 input port; PWR_KEY (P4) is pulled up, pressed = low */
    if (!exio_dev || i2c_master_transmit_receive(exio_dev, &reg, 1, &in, 1, 20) != ESP_OK) return false;
    return !(in & 0x10);
}
static bool gauge_u16(uint8_t reg, uint16_t *value) {
    uint8_t d[2];
    if (i2c_master_transmit_receive(gauge_dev, &reg, 1, d, 2, 20) != ESP_OK) return false;
    *value = d[0] | d[1] << 8;
    return true;
}
bool cyd_battery(int64_t now, int *percent, bool *charging) {
    static int64_t next;
    static bool present, charge;
    static int soc;
    if (gauge_dev && now >= next) {
        next = now + 5000000;
        uint16_t status, mv, soc_raw, ma;   /* BatteryStatus 0x0A, Voltage 0x08, StateOfCharge 0x2C, Current 0x0C */
        if (gauge_u16(0x0A, &status) && gauge_u16(0x08, &mv) && gauge_u16(0x2C, &soc_raw) && gauge_u16(0x0C, &ma)) {
            present = (status & 0x0008) && mv > 2800 && soc_raw <= 100;   /* BATTPRES and a plausible cell */
            soc = soc_raw;
            charge = (int16_t)ma > 0;   /* signed mA: positive while charging */
        } else present = false;
    }
    *percent = soc;
    *charging = charge;
    return present;
}
#elif CYD_PIN_TP_IRQ >= 0
bool cyd_battery(int64_t now, int *percent, bool *charging) { return false; }
bool cyd_power_key(void) { return false; }
bool cyd_touch_down(void) { return gpio_get_level(CYD_PIN_TP_IRQ) == 0; }
#else
bool cyd_battery(int64_t now, int *percent, bool *charging) { return false; }
bool cyd_power_key(void) { return false; }
bool cyd_touch_down(void) { return false; }   /* board without a touch panel */
#endif

static void plain_out(int pin, int level) {
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, level);
}

static void ctl_pins(void) {
    plain_out(CYD_PIN_LCD_DC, 1);
#if CYD_PIN_TP_CS >= 0
    plain_out(CYD_PIN_TP_CS, 1);
#endif
#if CYD_PIN_SD_CS >= 0
    plain_out(CYD_PIN_SD_CS, 1);
#endif
    gpio_set_direction(CYD_PIN_BL, GPIO_MODE_OUTPUT);
}

void cyd_reclaim_pins(void) {
    if (bus_up) {
        spi_bus_remove_device(lcd_dev);
        if (tp_dev) spi_bus_remove_device(tp_dev);
        spi_bus_free(SPI2_HOST);
        bus_up = false;
    }
    ctl_pins();
    /* An output pad without input enable always reads 0: restore the
     * remembered state, never gpio_get_level (that switched the light off). */
    gpio_set_level(CYD_PIN_BL, bl_on);
    bus_open();
}

static void lcd_cmd(uint8_t c, const uint8_t *data, int n) {
    spi_transaction_t t = { .length = 8, .flags = SPI_TRANS_USE_TXDATA, .tx_data = {c} };
    gpio_set_level(CYD_PIN_LCD_DC, 0);
    spi_device_polling_transmit(lcd_dev, &t);
    gpio_set_level(CYD_PIN_LCD_DC, 1);
    if (n > 0) {
        spi_transaction_t d = { .length = 8 * n, .tx_buffer = data };
        spi_device_polling_transmit(lcd_dev, &d);
    }
}

bool cyd_landscape(void) { return display_landscape; }
bool cyd_flipped(void) { return display_flipped; }

static void lcd_orientation(void) {
    /* MADCTL MY/MX/MV: portrait 00, landscape A0 (MV MY); a 180-degree turn toggles MX and MY. */
    const uint8_t madctl = display_landscape ? (display_flipped ? 0x60 : 0xA0) : (display_flipped ? 0xC0 : 0x00);
    lcd_cmd(0x36, &madctl, 1);
}

void cyd_set_orientation(bool landscape, bool flipped) {
    if (display_landscape == landscape && display_flipped == flipped) return;
    display_landscape = landscape;
    display_flipped = flipped;
    lcd_orientation();
    nvs_handle_t h;
    esp_err_t err = nvs_open("cyd", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_u8(h, "landscape", landscape);
        if (err == ESP_OK) err = nvs_set_u8(h, "flip", flipped);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) printf("SCOUT display preference save failed: %d\n", (int)err);
}
void cyd_set_landscape(bool landscape) { cyd_set_orientation(landscape, display_flipped); }
void cyd_set_orientation_transient(bool landscape, bool flipped) {
    display_landscape = landscape;
    display_flipped = flipped;
    lcd_orientation();
}

static void lcd_window(int x, int y, int w, int h) {
    /* A narrower panel sits CYD_LCD_X_GAP columns into the controller's RAM;
     * in landscape (MV) that axis becomes the row address. */
    if (display_landscape) { x += CYD_LCD_Y_GAP; y += CYD_LCD_X_GAP; }
    else { x += CYD_LCD_X_GAP; y += CYD_LCD_Y_GAP; }
    uint8_t ca[4] = { x >> 8, x & 255, (x + w - 1) >> 8, (x + w - 1) & 255 };
    uint8_t ra[4] = { y >> 8, y & 255, (y + h - 1) >> 8, (y + h - 1) & 255 };
    lcd_cmd(0x2A, ca, 4);
    lcd_cmd(0x2B, ra, 4);
    lcd_cmd(0x2C, NULL, 0);
}

static void lcd_data(const void *p, size_t bytes) {
    const uint8_t *b = p;
    while (bytes) {
        size_t n = bytes > CYD_MAX_XFER ? CYD_MAX_XFER : bytes;
        spi_transaction_t d = { .length = 8 * n, .tx_buffer = b };
        spi_device_polling_transmit(lcd_dev, &d);
        b += n; bytes -= n;
    }
}

bool cyd_frame_ready(void) {
    if (!frame_buf)
        frame_buf = heap_caps_malloc(CYD_W * CYD_H * sizeof(*frame_buf),
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return frame_buf != NULL;
}

bool cyd_frame_begin(void) {
    frame_open = cyd_frame_ready();
    return frame_open;
}

static void frame_flush(int from, int to) {
    if (from >= to) return;
    const int width = cyd_width();
    const size_t capacity = CYD_MAX_W * CYD_BAND_LINES;
    const uint16_t *source = frame_buf + from * width;
    size_t remaining = (size_t)(to - from) * width;
    lcd_window(0, from, width, to - from);
    while (remaining) {
        size_t count = remaining < capacity ? remaining : capacity;
        memcpy(band_buf, source, count * sizeof(*source));
        lcd_data(band_buf, count * sizeof(*source));
        source += count;
        remaining -= count;
    }
}

/* ------------------------------------------------------- edge flash */
/* With a PSRAM frame buffer every draw also lands in it, so it always shadows the screen:
 * the edge flash blends over that copy and restores the edges from it. */
#define BORDER_W 18
static uint16_t border_colour;
static unsigned border_strength;
static bool border_dirty;

static void border_touch(int x, int y, int w, int h) {
    if (border_strength && (x < BORDER_W || y < BORDER_W ||
                            x + w > cyd_width() - BORDER_W || y + h > cyd_height() - BORDER_W))
        border_dirty = true;   /* the draw covered part of the flash: send it again */
}

static uint16_t blend(uint16_t wire, uint16_t colour_wire, unsigned alpha) {
    const unsigned a = (uint16_t)(wire >> 8 | wire << 8), c = (uint16_t)(colour_wire >> 8 | colour_wire << 8);
    const unsigned r = ((a >> 11) * (255 - alpha) + (c >> 11) * alpha) / 255;
    const unsigned g = (((a >> 5) & 63) * (255 - alpha) + ((c >> 5) & 63) * alpha) / 255;
    const unsigned b = ((a & 31) * (255 - alpha) + (c & 31) * alpha) / 255;
    const uint16_t v = (uint16_t)(r << 11 | g << 5 | b);
    return (uint16_t)(v >> 8 | v << 8);
}

static void border_strip(int x0, int y0, int sw, int sh) {
    const int width = cyd_width(), height = cyd_height();
    const size_t capacity = CYD_MAX_W * CYD_BAND_LINES;
    size_t n = 0;
    lcd_window(x0, y0, sw, sh);
    for (int y = y0; y < y0 + sh; y++)
        for (int x = x0; x < x0 + sw; x++) {
            uint16_t px = frame_buf[y * width + x];
            int d = x < y ? x : y;
            if (width - 1 - x < d) d = width - 1 - x;
            if (height - 1 - y < d) d = height - 1 - y;
            if (border_strength && d < BORDER_W) {   /* quadratic fade: solid at the edge, gone at BORDER_W */
                const unsigned depth = (unsigned)(BORDER_W - d);
                px = blend(px, border_colour, border_strength * depth * depth / (BORDER_W * BORDER_W));
            }
            band_buf[n++] = px;
            if (n == capacity) { lcd_data(band_buf, n * 2); n = 0; }
        }
    if (n) lcd_data(band_buf, n * 2);
}

bool cyd_border(uint16_t colour, unsigned strength) {
    if (!frame_buf || frame_open) return false;
    if (strength > 255) strength = 255;
    if (strength == border_strength && (!strength || colour == border_colour) && !border_dirty) return true;
    border_colour = colour;
    border_strength = strength;
    border_dirty = false;
    const int width = cyd_width(), height = cyd_height();
    border_strip(0, 0, width, BORDER_W);
    border_strip(0, height - BORDER_W, width, BORDER_W);
    border_strip(0, BORDER_W, BORDER_W, height - 2 * BORDER_W);
    border_strip(width - BORDER_W, BORDER_W, BORDER_W, height - 2 * BORDER_W);
    return true;
}

void cyd_frame_end(int skip_from, int skip_to) {
    if (!frame_open) return;
    frame_open = false;
    frame_flush(0, skip_from);
    frame_flush(skip_to, cyd_height());
    if (border_strength) border_dirty = true;
}

static bool clip(int *x, int *y, int *w, int *h) {
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    int width = cyd_width(), height = cyd_height();
    if (*x + *w > width) *w = width - *x;
    if (*y + *h > height) *h = height - *y;
    return *w > 0 && *h > 0;
}

/* ------------------------------------------------- translucent colours */
/* Pixels drawn in a registered colour are blended with what is already under them (the frame buffer
 * shadows the screen), so buttons let the wallpaper show through. Only with a PSRAM frame buffer. */
static uint16_t tl_colour[2];
static unsigned tl_alpha = 255;
static uint16_t *tl_buf;   /* one DMA-capable row: the pixels to send may be the band buffer itself */

void cyd_translucent(uint16_t colour_a, uint16_t colour_b, unsigned alpha) {
    tl_colour[0] = colour_a;
    tl_colour[1] = colour_b;
    tl_alpha = alpha > 255 ? 255 : alpha;
}
static inline bool tl_match(uint16_t c) { return c == tl_colour[0] || c == tl_colour[1]; }
static bool tl_active(void) { return tl_alpha < 255 && frame_buf && tl_buf; }
static void tl_row(uint16_t *row, int x, int y, int w) {
    const uint16_t *under = frame_buf + y * cyd_width() + x;
    for (int i = 0; i < w; i++)
        if (tl_match(row[i])) row[i] = blend(under[i], row[i], tl_alpha);
}

static void blit_plain(int x, int y, int w, int h, const uint16_t *px) {
    if (frame_open) {
        int width = cyd_width();
        if (x < 0 || y < 0 || w > width - x || h > cyd_height() - y) return;
        for (int row = 0; row < h; row++)
            memcpy(frame_buf + (y + row) * width + x, px + row * w, (size_t)w * sizeof(*px));
        return;
    }
    if (frame_buf && x >= 0 && y >= 0 && w <= cyd_width() - x && h <= cyd_height() - y) {
        for (int row = 0; row < h; row++)   /* keep the shadow copy current */
            memcpy(frame_buf + (y + row) * cyd_width() + x, px + row * w, (size_t)w * sizeof(*px));
        border_touch(x, y, w, h);
    }
    lcd_window(x, y, w, h);
    lcd_data(px, (size_t)w * h * 2);
}

void cyd_blit(int x, int y, int w, int h, const uint16_t *px) {
    if (w <= 0 || h <= 0) return;
    if (tl_active() && x >= 0 && y >= 0 && w <= cyd_width() - x && h <= cyd_height() - y && w <= CYD_MAX_W) {
        bool any = false;
        for (size_t i = 0; i < (size_t)w * h && !any; i++) any = tl_match(px[i]);
        if (any) {
            for (int r = 0; r < h; r++) {
                memcpy(tl_buf, px + r * w, (size_t)w * sizeof(*px));
                tl_row(tl_buf, x, y + r, w);
                blit_plain(x, y + r, w, 1, tl_buf);
            }
            return;
        }
    }
    blit_plain(x, y, w, h, px);
}

void cyd_fill(int x, int y, int w, int h, uint16_t colour) {
    if (!clip(&x, &y, &w, &h)) return;
    if (tl_active() && tl_match(colour)) {
        for (int r = 0; r < h; r++) {
            for (int i = 0; i < w; i++) tl_buf[i] = colour;
            tl_row(tl_buf, x, y + r, w);
            blit_plain(x, y + r, w, 1, tl_buf);
        }
        return;
    }
    if (frame_open) {
        int width = cyd_width();
        for (int row = 0; row < h; row++) {
            uint16_t *dst = frame_buf + (y + row) * width + x;
            for (int col = 0; col < w; col++) dst[col] = colour;
        }
        return;
    }
    if (frame_buf) {   /* keep the shadow copy current */
        const int width = cyd_width();
        for (int row = 0; row < h; row++) {
            uint16_t *dst = frame_buf + (y + row) * width + x;
            for (int col = 0; col < w; col++) dst[col] = colour;
        }
        border_touch(x, y, w, h);
    }
    unsigned chunk = CYD_MAX_W * CYD_BAND_LINES;
    unsigned total = (unsigned)w * h;
    unsigned fillc = total < chunk ? total : chunk;
    for (unsigned j = 0; j < fillc; j++) band_buf[j] = colour;
    lcd_window(x, y, w, h);
    while (total) {
        unsigned n = total > chunk ? chunk : total;
        lcd_data(band_buf, n * 2);
        total -= n;
    }
}
void cyd_hline(int x, int y, int w, uint16_t c) { cyd_fill(x, y, w, 1, c); }
void cyd_vline(int x, int y, int h, uint16_t c) { cyd_fill(x, y, 1, h, c); }

int cyd_text_width(const char *s, int scale) { return (int)strlen(s) * 6 * scale; }

int cyd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale) {
    if (scale < 1) scale = 1;
    int cw = 6 * scale, ch = 8 * scale;
    /* One glyph at a time, in strips of rows that fit the band buffer
     * (a scale-4 glyph is 768 px; the buffer can be as small as 320 px). */
    const int strip = (CYD_MAX_W * CYD_BAND_LINES) / cw;
    const int width = cyd_width(), height = cyd_height();
    for (; *s; s++, x += cw) {
        if (x >= width) break;
        if (x + cw > width || y + ch > height) continue;
        unsigned c = (unsigned char)*s;
        const uint8_t *g = (c >= 0x20 && c < 0x7F) ? cyd_font5x7[c - 0x20] : cyd_font5x7['?' - 0x20];
        for (int r0 = 0; r0 < ch; r0 += strip) {
            int rows = ch - r0 < strip ? ch - r0 : strip;
            for (int r = 0; r < rows; r++)
                for (int col = 0; col < cw; col++) {
                    int gc = col / scale, gr = (r0 + r) / scale;
                    bool on = gc < 5 && (g[gc] >> gr) & 1;
                    band_buf[r * cw + col] = on ? fg : bg;
                }
            cyd_blit(x, y + r0, cw, rows, band_buf);
        }
    }
    return x;
}

void cyd_backlight(bool on) { bl_on = on; gpio_set_level(CYD_PIN_BL, on ? 1 : 0); }

void cyd_display_sleep(bool sleep) {
    if (sleep) { cyd_backlight(false); lcd_cmd(0x10, NULL, 0); }   /* SLPIN */
    else { lcd_cmd(0x11, NULL, 0); vTaskDelay(pdMS_TO_TICKS(120)); cyd_backlight(true); }   /* SLPOUT */
}

bool cyd_boot_pressed(void) {
    gpio_set_direction(CYD_PIN_BOOT, GPIO_MODE_INPUT);
    gpio_set_pull_mode(CYD_PIN_BOOT, GPIO_PULLUP_ONLY);
    return gpio_get_level(CYD_PIN_BOOT) == 0;
}

/* ------------------------------------------------------------- touch */
static uint16_t tp_xfer(uint8_t cmd) {
    spi_transaction_t t = { .length = 24, .flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA,
                            .tx_data = {cmd, 0, 0} };
    spi_device_polling_transmit(tp_dev, &t);
    return (uint16_t)(((t.rx_data[1] << 8) | t.rx_data[2]) >> 3);
}
static uint16_t med3(uint16_t a, uint16_t b, uint16_t c) {
    if (a > b) { uint16_t t = a; a = b; b = t; }
    if (b > c) b = c;
    return a > b ? a : b;
}
/* Raw 12-bit readings, true when the pressure exceeds the threshold. */
static bool tp_raw(int *rx, int *ry) {
    if (!tp_dev || !CONFIG_CYD_C5_TOUCH) { *rx = *ry = 0; return false; }
    /* The PARLIO capture path may have reset pad 1: make it a CS again. */
    gpio_set_direction(CYD_PIN_TP_CS, GPIO_MODE_OUTPUT);
    gpio_set_level(CYD_PIN_TP_CS, 0);
    int z1 = tp_xfer(0xB1), z2 = tp_xfer(0xC1);
    int z = z1 + 4095 - z2;
    bool down = z1 > 50 && z > 400;
    if (down) {
        uint16_t x0 = tp_xfer(0xD1), x1 = tp_xfer(0xD1), x2 = tp_xfer(0xD1);
        uint16_t y0 = tp_xfer(0x91), y1 = tp_xfer(0x91), y2 = tp_xfer(0x90);
        *rx = med3(x0, x1, x2); *ry = med3(y0, y1, y2);
    } else tp_xfer(0x90);   /* power down, PENIRQ enabled */
    gpio_set_level(CYD_PIN_TP_CS, 1);
    return down;
}

/* Keep landscape calibration in its original coordinate system. */
static void touch_display_point(int *x, int *y) {
    /* Landscape calibration is mirrored; a flipped panel mirrors once more. */
    if (display_landscape != display_flipped) {
        *x = cyd_width() - 1 - *x;
        *y = cyd_height() - 1 - *y;
    }
}

bool cyd_touch(int *x, int *y) {
    int rx, ry;
#if CYD_TOUCH_I2C
    /* Panel-native portrait coordinates, mapped through the same MADCTL turn as the picture. */
    if (!cst_read(&rx, &ry)) return false;
    rx = rx < 0 ? 0 : rx >= CYD_W ? CYD_W - 1 : rx;
    ry = ry < 0 ? 0 : ry >= CYD_H ? CYD_H - 1 : ry;
    if (!display_landscape) {
        *x = display_flipped ? CYD_W - 1 - rx : rx;
        *y = display_flipped ? CYD_H - 1 - ry : ry;
    } else if (!display_flipped) {   /* MADCTL A0: MV + MY */
        *x = CYD_H - 1 - ry; *y = rx;
    } else {                         /* MADCTL 60: MV + MX */
        *x = ry; *y = CYD_W - 1 - rx;
    }
    return true;
#endif
    if (!tp_raw(&rx, &ry)) return false;
    const int width = cyd_width(), height = cyd_height();
    int a = cal.swap ? ry : rx, b = cal.swap ? rx : ry;
    if (!cal.valid || cal.a1 == cal.a0 || cal.b1 == cal.b0) {
        *x = rx * width / 4096; *y = ry * height / 4096;
    } else {
        int sx = 20 + (a - cal.a0) * (width - 40) / (cal.a1 - cal.a0);
        int sy = 20 + (b - cal.b0) * (height - 40) / (cal.b1 - cal.b0);
        *x = sx < 0 ? 0 : sx >= width ? width - 1 : sx;
        *y = sy < 0 ? 0 : sy >= height ? height - 1 : sy;
    }
    touch_display_point(x, y);
    return true;
}

static void cross(int x, int y, uint16_t c) {
    cyd_hline(x - 10, y, 21, c);
    cyd_vline(x, y - 10, 21, c);
}
static void wait_tap(int *rx, int *ry) {
    int dummy;
    while (tp_raw(&dummy, &dummy)) vTaskDelay(pdMS_TO_TICKS(20));      /* release first */
    vTaskDelay(pdMS_TO_TICKS(100));
    long sx = 0, sy = 0; int n = 0;
    for (;;) {
        int x, y;
        if (tp_raw(&x, &y)) { sx += x; sy += y; if (++n >= 12) break; }
        else n = 0, sx = sy = 0;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    *rx = (int)(sx / n); *ry = (int)(sy / n);
    while (tp_raw(&dummy, &dummy)) vTaskDelay(pdMS_TO_TICKS(20));
}

static const char *cal_key(void) { return display_landscape ? "tcal" : "tcal_portrait"; }

static void cal_load(void) {
    nvs_handle_t h;
    size_t len = sizeof(cal);
    memset(&cal, 0, sizeof(cal));
    if (nvs_open("cyd", NVS_READONLY, &h) != ESP_OK) return;
    if (nvs_get_blob(h, cal_key(), &cal, &len) != ESP_OK || len != sizeof(cal)) memset(&cal, 0, sizeof(cal));
    nvs_close(h);
}
static void cal_save(void) {
    nvs_handle_t h;
    if (nvs_open("cyd", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, cal_key(), &cal, sizeof(cal));
    nvs_commit(h);
    nvs_close(h);
}

void cyd_touch_calibrate(bool force) {
    if (!tp_dev || !CONFIG_CYD_C5_TOUCH) return;
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); nvs_flash_init(); }
    cal_load();
    if (cal.valid && cal.a1 != cal.a0 && cal.b1 != cal.b0 && !force && !cyd_boot_pressed()) return;
    const int width = cyd_width(), height = cyd_height();
    const int tx[3] = {20, width - 20, 20}, ty[3] = {20, 20, height - 20};
    int rx[3], ry[3];
    cyd_fill(0, 0, width, height, CYD_BLACK);
    cyd_label(24, height / 2 - 41, "Touch calibration", CYD_WHITE, CYD_BLACK, CYD_FONT_TITLE);
    cyd_label(24, height / 2 - 9, "Tap each cross with a stylus", CYD_GREY, CYD_BLACK, CYD_FONT_SMALL);
    for (int k = 0; k < 3; k++) {
        int x = tx[k], y = ty[k];
        touch_display_point(&x, &y);
        cross(x, y, CYD_YELLOW);
        wait_tap(&rx[k], &ry[k]);
        cross(x, y, CYD_BLACK);
    }
    /* Screen x runs from target 0 to 1, screen y from target 0 to 2. */
    int dxx = rx[1] - rx[0], dxy = ry[1] - ry[0];
    cal.swap = (dxy < 0 ? -dxy : dxy) > (dxx < 0 ? -dxx : dxx);
    if (cal.swap) { cal.a0 = ry[0]; cal.a1 = ry[1]; cal.b0 = rx[0]; cal.b1 = rx[2]; }
    else          { cal.a0 = rx[0]; cal.a1 = rx[1]; cal.b0 = ry[0]; cal.b1 = ry[2]; }
    cal.valid = 1;
    cal_save();
    cyd_fill(0, 0, width, height, CYD_BLACK);
}

/* ------------------------------------------------------------- init */
esp_err_t cyd_init(void) { return cyd_init_with_bus_hook(NULL); }

esp_err_t cyd_init_with_bus_hook(void (*setup)(void)) {
    if (!band_buf) band_buf = heap_caps_malloc(CYD_MAX_XFER, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!band_buf) return ESP_ERR_NO_MEM;
    cyd_frame_ready();   /* from the first draw on, the PSRAM frame buffer shadows the screen */
    if (!tl_buf) tl_buf = heap_caps_malloc(CYD_MAX_W * sizeof(*tl_buf), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    gpio_reset_pin(CYD_PIN_BL);
    ctl_pins();
    gpio_set_level(CYD_PIN_BL, 0);
    esp_err_t e = bus_open();
    if (e != ESP_OK) return e;
#if CYD_TOUCH_I2C
    if (!cst_dev) touch_i2c_init();
#endif
    if (setup) setup();
#if CYD_PIN_LCD_RST >= 0
    plain_out(CYD_PIN_LCD_RST, 0);           /* hardware reset, then SWRESET as on the CYD */
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(CYD_PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
#endif
    lcd_cmd(0x01, NULL, 0);                  /* SWRESET (RST is tied to EN on the CYD) */
    vTaskDelay(pdMS_TO_TICKS(150));
    lcd_cmd(0x11, NULL, 0);                  /* SLPOUT */
    vTaskDelay(pdMS_TO_TICKS(120));
    nvs_handle_t h;
    if (nvs_open("cyd", NVS_READONLY, &h) == ESP_OK) {
        uint8_t saved = 0;
        display_landscape = nvs_get_u8(h, "landscape", &saved) == ESP_OK && saved == 1;
        display_flipped = nvs_get_u8(h, "flip", &saved) == ESP_OK && saved == 1;
        nvs_close(h);
    }
    static const uint8_t colmod = 0x55;
    lcd_cmd(0x3A, &colmod, 1);               /* 16 bit/px */
    lcd_orientation();
    /* INVOFF for the RockBase panel (TFT_INVERSION_OFF); INVON for IPS panels. */
    lcd_cmd(CYD_LCD_INVERT ? 0x21 : 0x20, NULL, 0);
    lcd_cmd(0x13, NULL, 0);                  /* NORON */
    cyd_fill(0, 0, cyd_width(), cyd_height(), CYD_BLACK);
    lcd_cmd(0x29, NULL, 0);                  /* DISPON */
    cyd_backlight(true);
    return ESP_OK;
}
