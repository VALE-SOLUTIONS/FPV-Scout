/* SPDX-License-Identifier: GPL-3.0-or-later
 * Waveshare ESP32-S3-Touch-LCD-1.69: ST7789V2 / CST816T.
 * Inter glyph atlas reused from FPV Scout; see components/cyd_c5/FONT-LICENSE.txt. */
#include "scout_dual.h"
#include "cyd_font_smooth_data.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>

#define WIDTH 240
#define HEIGHT 280
#define ROWS 16
#define HISTORY 22
static uint16_t *pixels, *transfer;
static spi_device_handle_t lcd;
static i2c_master_dev_handle_t touch;
static bool held, touching;
static int8_t history[2][HISTORY][SCOUT_BINS];
static scout_sweep_t shown[2];

static uint16_t rgb(unsigned r, unsigned g, unsigned b) {
    unsigned c=((r>>3)<<11)|((g>>2)<<5)|(b>>3);
    return (uint16_t)((c>>8)|(c<<8)); /* ST7789 wire byte order */
}
static void output(int pin, int level) {
    ESP_ERROR_CHECK(gpio_reset_pin(pin)); ESP_ERROR_CHECK(gpio_set_direction(pin, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(pin, level));
}
static void command(uint8_t cmd, const uint8_t *data, unsigned size) {
    spi_transaction_t t={.length=8, .flags=SPI_TRANS_USE_TXDATA, .tx_data={cmd}};
    gpio_set_level(4, 0); ESP_ERROR_CHECK(spi_device_polling_transmit(lcd, &t)); gpio_set_level(4, 1);
    if (size) { spi_transaction_t d={.length=8*size, .tx_buffer=data}; ESP_ERROR_CHECK(spi_device_polling_transmit(lcd, &d)); }
}
static void rectangle(int x, int y, int w, int h, uint16_t color) {
    for (int yy=y; yy<y+h && yy<HEIGHT; yy++)
        for (int xx=x; xx<x+w && xx<WIDTH; xx++) if (xx>=0 && yy>=0) pixels[yy*WIDTH+xx]=color;
}
static void label(int x, int y, const char *text, uint16_t fg, unsigned font) {
    const cyd_smooth_font_t *f=&cyd_smooth_fonts[font];
    for (; *text; text++) {
        unsigned c=(unsigned char)*text;
        const cyd_glyph_t *g=&f->glyphs[(c>=32 && c<=126 ? c : '?')-32];
        for (unsigned row=0; row<g->h; row++) for (unsigned col=0; col<g->w; col++) {
            int xx=x+g->left+col, yy=y+g->top+row;
            if (xx<0 || xx>=WIDTH || yy<0 || yy>=HEIGHT) continue;
            unsigned index=row*g->w+col, packed=f->pixels[g->offset+index/2];
            unsigned a=index&1 ? packed&15 : packed>>4;
            if (!a) continue;
            unsigned bg=pixels[yy*WIDTH+xx]; bg=(bg>>8)|((bg&255)<<8);
            unsigned fgc=(fg>>8)|((fg&255)<<8);
            unsigned r=(((fgc>>11)*a+(bg>>11)*(15-a)+7)/15);
            unsigned green=((((fgc>>5)&63)*a+((bg>>5)&63)*(15-a)+7)/15);
            unsigned b=(((fgc&31)*a+(bg&31)*(15-a)+7)/15);
            unsigned value=(r<<11)|(green<<5)|b;
            pixels[yy*WIDTH+xx]=(value>>8)|(value<<8);
        }
        x+=g->advance;
    }
}
static void flush(void) {
    uint8_t col[]={0,0,0,239}, row[]={0,20,1,43}; /* native 320 rows: visible 20..299 */
    command(0x2a, col, sizeof(col)); command(0x2b, row, sizeof(row)); command(0x2c, NULL, 0);
    for (unsigned y=0; y<HEIGHT; y+=ROWS) {
        unsigned rows=HEIGHT-y<ROWS ? HEIGHT-y : ROWS;
        memcpy(transfer, pixels+y*WIDTH, rows*WIDTH*2);
        spi_transaction_t t={.length=rows*WIDTH*16, .tx_buffer=transfer};
        ESP_ERROR_CHECK(spi_device_polling_transmit(lcd, &t));
    }
}
void scout_display_init(void) {
    output(41, 1); output(15, 0); output(4, 1); output(8, 0);
    vTaskDelay(pdMS_TO_TICKS(20)); gpio_set_level(8, 1); vTaskDelay(pdMS_TO_TICKS(120));
    spi_bus_config_t bus={.mosi_io_num=7, .miso_io_num=-1, .sclk_io_num=6,
        .quadwp_io_num=-1, .quadhd_io_num=-1, .max_transfer_sz=WIDTH*ROWS*2};
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    spi_device_interface_config_t device={.clock_speed_hz=40000000, .mode=0, .spics_io_num=5, .queue_size=1};
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &device, &lcd));
    command(0x11, NULL, 0); vTaskDelay(pdMS_TO_TICKS(120));
    uint8_t mode=0x55; command(0x3a, &mode, 1);
    mode=0; command(0x36, &mode, 1); command(0x21, NULL, 0); command(0x29, NULL, 0);
    pixels=heap_caps_malloc(WIDTH*HEIGHT*2, MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    transfer=heap_caps_malloc(WIDTH*ROWS*2, MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
    ESP_ERROR_CHECK(pixels && transfer ? ESP_OK : ESP_ERR_NO_MEM);
    memset(history, SCOUT_MISSING, sizeof(history));
    rectangle(0, 0, WIDTH, HEIGHT, rgb(8,12,20)); label(20,100,"FPV SCOUT",rgb(230,240,255),2);
    label(20,130,"Starting both scanners...",rgb(90,170,200),0); flush(); gpio_set_level(15, 1);
    output(13, 0); vTaskDelay(pdMS_TO_TICKS(10)); gpio_set_level(13, 1); vTaskDelay(pdMS_TO_TICKS(80));
    i2c_master_bus_config_t config={.i2c_port=I2C_NUM_0, .sda_io_num=11, .scl_io_num=10,
        .clk_source=I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt=7, .flags.enable_internal_pullup=true};
    i2c_master_bus_handle_t i2c;
    ESP_ERROR_CHECK(i2c_new_master_bus(&config, &i2c));
    i2c_device_config_t dev={.dev_addr_length=I2C_ADDR_BIT_LEN_7, .device_address=0x15, .scl_speed_hz=400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(i2c, &dev, &touch));
}
void scout_display_history(const scout_sweep_t *s, bool remote) {
    if (held) return;
    unsigned band=remote?1:0;
    memmove(history[band][1], history[band][0], (HISTORY-1)*SCOUT_BINS);
    memcpy(history[band][0], s->level, SCOUT_BINS); shown[band]=*s;
}
static uint16_t heat(int level) {
    if (level==SCOUT_MISSING) return rgb(15,21,31);
    int v=(level+90)*4;
    if (v<0) v=0;
    if (v>255) v=255;
    return rgb(v>130?(v-130)*2:0, v, v<128?60+v:255-v);
}
static void card(int y, const char *name, const scout_sweep_t *s, unsigned band, bool live) {
    uint16_t accent=band?rgb(245,165,65):rgb(50,210,185);
    rectangle(8,y,224,94,rgb(17,24,37)); label(14,y+4,name,accent,1);
    char line[64]; int peak=scout_peak(s);
    if (live && peak>=0) snprintf(line,sizeof(line),"%u MHz   %d dBFS",scout_bin_mhz(s,peak),s->level[peak]);
    else snprintf(line,sizeof(line),"%s",!live?"Waiting for C5 UART":"No valid RF samples");
    label(14,y+24,line,rgb(225,230,239),0);
    for (unsigned x=0; x<SCOUT_BINS; x++) {
        int level=s->level[x], h=level==SCOUT_MISSING?0:(level+100)*28/100;
        if(h<0)h=0;
        if(h>28)h=28;
        if(live) rectangle(14+x*212/SCOUT_BINS,y+65-h,2,h,accent);
        for (unsigned row=0; row<HISTORY; row++)
            rectangle(14+x*212/SCOUT_BINS,y+67+row,2,1,live?heat(history[band][row][x]):rgb(23,27,34));
    }
}
void scout_display_update(const scout_sweep_t *local, const scout_sweep_t *remote, bool live) {
    uint8_t reg=0x02, data[5];
    bool down=false; int x=0,y=0;
    if (i2c_master_transmit_receive(touch,&reg,1,data,sizeof(data),15)==ESP_OK && (data[0]&15)==1) {
        x=((data[1]&15)<<8)|data[2]; y=((data[3]&15)<<8)|data[4]; down=x<WIDTH && y<HEIGHT;
    }
    if (down && !touching && y>=245) {
        if(x<120) held=!held;
        else memset(history, SCOUT_MISSING, sizeof(history));
        printf("SCOUT UI touch x=%d y=%d hold=%u\n",x,y,held);
    }
    touching=down;
    if(!held) {shown[0]=*local; shown[1]=*remote;}
    rectangle(0,0,WIDTH,HEIGHT,rgb(8,12,20));
    label(17,10,"FPV SCOUT",rgb(235,242,252),2);
    label(18,34,held?"DISPLAY HELD / SCANS RUN":"S3 + C5  /  DUAL RF",rgb(120,140,163),0);
    card(53,"2.4 GHz / S3",&shown[0],0,true);
    card(151,live?"5.8 GHz / C5":"5.8 GHz / OFFLINE",&shown[1],1,live);
    rectangle(14,250,102,23,rgb(24,43,59)); rectangle(124,250,102,23,rgb(24,43,59));
    label(38,253,held?"RESUME":"HOLD",rgb(210,230,240),0);
    label(154,253,"CLEAR",rgb(210,230,240),0);
    flush();
}
