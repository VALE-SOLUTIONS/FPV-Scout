/* SPDX-License-Identifier: GPL-3.0-or-later
 * Board-independent canvas API used by SignalScout's shared main views/fonts. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define CYD_W 240
#define CYD_H 320
#define CYD_MAX_W 320
#define CYD_BAND_LINES 4
#define CYD_PIN_TP_IRQ 0              /* >= 0: the S3 has touch, so the shared UI keeps touch controls */
#ifndef CONFIG_CYD_C5_BUZZER_GPIO
#define CONFIG_CYD_C5_BUZZER_GPIO 0   /* >= 0: the S3 has audio */
#endif
typedef enum {
    CYD_SIGNAL_NONE, CYD_SIGNAL_ANALOG, CYD_SIGNAL_DIGITAL, CYD_SIGNAL_CONTROL, CYD_SIGNAL_REMOTE_ID,
} cyd_signal_t;
void cyd_indicator_signal(cyd_signal_t kind,unsigned rate_hz);
void cyd_indicator_enable(bool led,bool sound);
bool cyd_flipped(void);
void cyd_set_orientation(bool landscape,bool flipped);
#define CYD_RGB(r,g,b) ((uint16_t)((((((r)&248)<<8)|(((g)&252)<<3)|((b)>>3))>>8)|((((((r)&248)<<8)|(((g)&252)<<3)|((b)>>3))&255)<<8)))
typedef enum {CYD_FONT_SMALL,CYD_FONT_UI,CYD_FONT_TITLE,CYD_FONT_NUMBER} cyd_font_t;
int cyd_width(void);
int cyd_height(void);
bool cyd_landscape(void);
void cyd_set_landscape(bool landscape);
void cyd_fill(int x,int y,int w,int h,uint16_t color);
void cyd_hline(int x,int y,int w,uint16_t color);
void cyd_blit(int x,int y,int w,int h,const uint16_t *data);
uint16_t *cyd_band(void);
bool cyd_frame_begin(void);
void cyd_frame_end(int from,int to);
int cyd_label_width(const char *text,cyd_font_t font);
void cyd_label(int x,int y,const char *text,uint16_t fg,uint16_t bg,cyd_font_t font);
void cyd_label_overlay_row(uint16_t *pixels,int row_x,int row_y,int width,int x,int y,const char *text,uint16_t fg,cyd_font_t font);

#ifdef ESP_PLATFORM
#include "esp_err.h"
esp_err_t cyd_init_with_bus_hook(void (*setup)(void));
esp_err_t cyd_indicator_init(void);
void cyd_indicator_rate(unsigned hz);
void cyd_indicator_test(void);
void cyd_reclaim_pins(void);
bool cyd_frame_ready(void);
bool cyd_touch(int *x,int *y);
void cyd_touch_calibrate(bool force);
bool cyd_boot_pressed(void);
#endif
static inline uint16_t cyd_rgb(unsigned r,unsigned g,unsigned b){return CYD_RGB(r,g,b);}
#define CYD_BLACK CYD_RGB(0,0,0)
#define CYD_WHITE CYD_RGB(255,255,255)
#define CYD_GREY CYD_RGB(90,90,90)
#define CYD_DGREY CYD_RGB(30,30,38)
#define CYD_YELLOW CYD_RGB(255,220,0)
#define CYD_CYAN CYD_RGB(0,220,255)
#define CYD_GREEN CYD_RGB(0,230,90)
#define CYD_RED CYD_RGB(255,40,40)
#define CYD_BLUE CYD_RGB(40,90,255)
