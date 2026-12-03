/* SPDX-License-Identifier: GPL-3.0-or-later
 * Waveshare ESP32-S3-Touch-LCD-1.69: ST7789V2 / CST816T. */
#include "scout_dual.h"
#include "features.h"
#include "draw.h"
#include "battery.h"
#include "viewport.h"
#include "touch_input.h"
#if CONFIG_SCOUT_BOARD_AMOLED206
#include "board206.h"
#include "voice206.h"
#include "battery_bar.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#define SCOUT_S3_PORT 1
#include "ui_render.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <inttypes.h>
#include <stdio.h>

#define ROWS 16
static bool status_live,status_paused;
static uint16_t *transfer;
static spi_device_handle_t lcd;
static i2c_master_dev_handle_t touch;
static QueueHandle_t touch_events;
typedef scout_touch_event_t touch_event_t;
static portMUX_TYPE touch_mux=portMUX_INITIALIZER_UNLOCKED;
static struct {bool down;int sx,sy,x,y;int64_t at;} touch_visual;
static int shade_x,shade_y,shade_w,shade_h;
static unsigned shade_alpha;
static const char *touch_hint="";
static void touch_feedback_prepare(void);
static int feedback_x,feedback_y;
static int64_t feedback_until,feedback_preview_until;
static touch_event_t feedback_preview;
static bool feedback_visible;
static void touch_task(void *unused) {
    (void)unused;scout_contact_t contact={0};
    for(;;) {
        uint8_t reg=2,data[5];int64_t now=esp_timer_get_time();
        bool read=i2c_master_transmit_receive(touch,&reg,1,data,sizeof(data),10)==ESP_OK;
        bool expired;
        portENTER_CRITICAL(&touch_mux);expired=now-touch_visual.at>60000 || (contact.tracking && !touch_visual.down);portEXIT_CRITICAL(&touch_mux);
        if(read || expired) {
            int x=read?((data[1]&15)<<8)|data[2]:contact.end_x,y=read?((data[3]&15)<<8)|data[4]:contact.end_y;
            bool down=read && (data[0]&15)==1 && x<PANEL_W && y<PANEL_H;
            touch_event_t event;bool accepted=scout_contact_sample(&contact,down,x,y,now,&event);
            portENTER_CRITICAL(&touch_mux);
            touch_visual.down=down;touch_visual.at=now;
            if(down){touch_visual.sx=contact.press.x;touch_visual.sy=contact.press.y;touch_visual.x=x;touch_visual.y=y;}
            portEXIT_CRITICAL(&touch_mux);
            if(accepted)(void)xQueueSend(touch_events,&event,0);
        }
        vTaskDelay(pdMS_TO_TICKS(8));
    }
}
static void output(int pin,int level) {
    ESP_ERROR_CHECK(gpio_reset_pin(pin));ESP_ERROR_CHECK(gpio_set_direction(pin,GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(pin,level));
}
static void command(uint8_t cmd,const uint8_t *data,unsigned size) {
    spi_transaction_t t={.length=8,.flags=SPI_TRANS_USE_TXDATA,.tx_data={cmd}};
    gpio_set_level(4,0);ESP_ERROR_CHECK(spi_device_polling_transmit(lcd,&t));gpio_set_level(4,1);
    if(size) {spi_transaction_t d={.length=8*size,.tx_buffer=data};ESP_ERROR_CHECK(spi_device_polling_transmit(lcd,&d));}
}
static uint16_t status_pixels[PANEL_H*STATUS_HEIGHT];
static void status_render(void) {
    touch_feedback_prepare();
    unsigned width=cyd_landscape()?VIEW_H:VIEW_W;char battery[24];int64_t now=esp_timer_get_time();
    bool valid=scout_battery_valid(&scout_battery,now);
#if CONFIG_SCOUT_BOARD_AMOLED206
    const cyd_font_t status_font=CYD_FONT_UI;
    const unsigned status_margin=24;
    if(valid)snprintf(battery,sizeof(battery),"%d.%02dV",scout_battery.millivolts/1000,(scout_battery.millivolts%1000)/10);
    else snprintf(battery,sizeof(battery),"--.--V");
    bool percent_valid=valid && scout_battery.percent>=0 && scout_battery.percent<=100;
    char percentage[8];
    if(percent_valid)snprintf(percentage,sizeof(percentage),"%d%%",scout_battery.percent);
    else snprintf(percentage,sizeof(percentage),"--%%");
    int battery_x=(width-cyd_label_width(battery,status_font))/2;
    int bar_x=width-status_margin-BATTERY_BAR_WIDTH;
    int percent_x=bar_x-5-cyd_label_width(percentage,CYD_FONT_SMALL);
    uint16_t bar_color=scout_battery.percent<=10?CYD_RED:scout_battery.percent<=20?CYD_YELLOW:CYD_RGB(64,218,190);
    const char *link=touch_hint[0]?touch_hint:status_live?"C5 online":status_paused?"C5 paused":"C5 waiting";
#else
    const cyd_font_t status_font=CYD_FONT_SMALL;
    const unsigned status_margin=8;
    if(valid)snprintf(battery,sizeof(battery),"BAT %d.%02dV",scout_battery.millivolts/1000,(scout_battery.millivolts%1000)/10);
    else snprintf(battery,sizeof(battery),"BAT --");
    int battery_x=width-status_margin-cyd_label_width(battery,status_font);
    const char *link=status_live?"C5 connected":status_paused?"C5 paused":"C5 waiting";
#endif
    for(unsigned y=0;y<STATUS_HEIGHT;y++) {
        uint16_t *row=status_pixels+y*width;for(unsigned x=0;x<width;x++)row[x]=CYD_RGB(10,14,20);
        cyd_label_overlay_row(row,0,y,width,battery_x,2,battery,valid && scout_battery.millivolts<3400?CYD_RED:CYD_WHITE,status_font);
        cyd_label_overlay_row(row,0,y,width,status_margin,2,link,status_live?CYD_GREEN:status_paused?CYD_YELLOW:CYD_RED,status_font);
#if CONFIG_SCOUT_BOARD_AMOLED206
        cyd_label_overlay_row(row,0,y,width,percent_x,4,percentage,CYD_WHITE,CYD_FONT_SMALL);
        scout_battery_bar_row(row,width,y,bar_x,scout_battery.percent,percent_valid,CYD_GREY,bar_color);
#else
        cyd_label_overlay_row(row,0,y,width,width/2-16,2,touch_hint,CYD_RGB(64,218,190),CYD_FONT_SMALL);
#endif
    }
}
static uint16_t physical_pixel(unsigned px,unsigned py) {
    int x,y;bool landscape=cyd_landscape();
    if(scout_viewport(landscape,px,py,&x,&y)) {
        int dx=(int)px-feedback_x,dy=(int)py-feedback_y,distance=dx*dx+dy*dy;
        if(feedback_visible && distance>=36 && distance<=81)return CYD_RGB(64,218,190);
        uint16_t color=pixels[y*WIDTH+x];
        if(feedback_visible && x>=shade_x && x<shade_x+shade_w && y>=shade_y && y<shade_y+shade_h)
            color=scout_touch_tint(color,CYD_RGB(64,218,190),shade_alpha);
        return color;
    }
    /* Fill the panel edge-to-edge while controls and touch stay inside the safe area. */
    if(!scout_panel_inside(px,py))return CYD_RGB(10,14,20);
    px-=PANEL_PADDING;py-=PANEL_PADDING;
    return landscape?status_pixels[(STATUS_HEIGHT-1-px)*VIEW_H+py]:status_pixels[py*VIEW_W+px];
}
static void flush(void) {
    status_render();
#if CONFIG_SCOUT_BOARD_AMOLED206
    for(unsigned y=0;y<PANEL_H;y+=ROWS) {
        unsigned rows=PANEL_H-y<ROWS?PANEL_H-y:ROWS;
        for(unsigned r=0;r<rows;r++)for(unsigned x=0;x<PANEL_W;x++)transfer[r*PANEL_W+x]=physical_pixel(x,y+r);
        board206_blit(y,rows,transfer);
    }
#else
    uint8_t col[]={0,0,0,239},row[]={0,20,1,43};
    command(0x2a,col,sizeof(col));command(0x2b,row,sizeof(row));command(0x2c,NULL,0);
    for(unsigned y=0;y<280;y+=ROWS) {
        unsigned rows=280-y<ROWS?280-y:ROWS;
        for(unsigned r=0;r<rows;r++)for(unsigned x=0;x<240;x++)transfer[r*240+x]=physical_pixel(x,y+r);
        spi_transaction_t t={.length=rows*240*16,.tx_buffer=transfer};ESP_ERROR_CHECK(spi_device_polling_transmit(lcd,&t));
    }
#endif
}
static void clear_plot(void) {
    memset(history,SCOUT_MISSING,sizeof(history));memset(peaks,SCOUT_MISSING,sizeof(peaks));
}
static void board_init(void) {
    ui_init(&ui);
    nvs_handle_t orientation;if(nvs_open("cyd",NVS_READONLY,&orientation)==ESP_OK){uint8_t value=0;(void)nvs_get_u8(orientation,"landscape",&value);nvs_close(orientation);scout_canvas_w=value==1?320:240;scout_canvas_h=value==1?240:320;}
#if CONFIG_SCOUT_BOARD_AMOLED206
    board206_init(&touch);
    pixels=heap_caps_malloc(SCOUT_CANVAS_PIXELS*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    transfer=heap_caps_malloc(PANEL_W*ROWS*2,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
    ESP_ERROR_CHECK(pixels && transfer?ESP_OK:ESP_ERR_NO_MEM);
    clear_plot();rectangle(0,0,WIDTH,HEIGHT,BG);
    label(20,100,"SignalScout",INK,2);label(20,132,"AMOLED 2.06 starting",TEAL,0);
    flush();
#else
    output(41,1);output(15,0);output(4,1);output(8,0);
    vTaskDelay(pdMS_TO_TICKS(20));gpio_set_level(8,1);vTaskDelay(pdMS_TO_TICKS(120));
    spi_bus_config_t bus={.mosi_io_num=7,.miso_io_num=-1,.sclk_io_num=6,
        .quadwp_io_num=-1,.quadhd_io_num=-1,.max_transfer_sz=WIDTH*ROWS*2};
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST,&bus,SPI_DMA_CH_AUTO));
    spi_device_interface_config_t device={.clock_speed_hz=40000000,.mode=0,.spics_io_num=5,.queue_size=1};
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST,&device,&lcd));
    command(0x11,NULL,0);vTaskDelay(pdMS_TO_TICKS(120));
    uint8_t mode=0x55;command(0x3a,&mode,1);mode=0;command(0x36,&mode,1);command(0x21,NULL,0);command(0x29,NULL,0);
    pixels=heap_caps_malloc(WIDTH*HEIGHT*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    transfer=heap_caps_malloc(WIDTH*ROWS*2,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
    ESP_ERROR_CHECK(pixels && transfer?ESP_OK:ESP_ERR_NO_MEM);clear_plot();
    rectangle(0,0,WIDTH,HEIGHT,BG);label(20,100,"SignalScout",INK,2);label(20,132,"Starting local receiver...",TEAL,0);
    flush();gpio_set_level(15,1);
    output(13,0);vTaskDelay(pdMS_TO_TICKS(10));gpio_set_level(13,1);vTaskDelay(pdMS_TO_TICKS(80));
    i2c_master_bus_config_t config={.i2c_port=I2C_NUM_0,.sda_io_num=11,.scl_io_num=10,
        .clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
    i2c_master_bus_handle_t i2c;ESP_ERROR_CHECK(i2c_new_master_bus(&config,&i2c));
    i2c_device_config_t dev={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x15,.scl_speed_hz=400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(i2c,&dev,&touch));
#endif
    touch_events=xQueueCreate(1,sizeof(touch_event_t));ESP_ERROR_CHECK(touch_events?ESP_OK:ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(touch_task,"scout_touch",3072,NULL,5,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
    scout_audio_init();scout_battery_init();
}
void scout_display_history(const scout_sweep_t *s,bool remote) {
    int peak=scout_peak(s),floor=ui_floor(s);
    scout_audio_observe(remote?1:0,peak>=0 && floor!=SCOUT_MISSING?(unsigned)(s->level[peak]-floor):0,esp_timer_get_time());
}
static void tap(int x,int y) {
#if CONFIG_SCOUT_BOARD_AMOLED206
    if(ui.page==UI_AUDIO && y>=266 && y<304) {
        if(x<160)scout_voice_enable(!scout_voice_enabled);else scout_voice_test();
        return;
    }
#endif
    unsigned action=ui_tap(&ui,x,y);
    if(action==UI_CLEAR_PLOT)clear_plot();
    else if(action==UI_TRANSPORT_TOGGLE)scout_link_set_transport(scout_link.transport==LINK_WIRED?LINK_WIRELESS:LINK_WIRED);
    else if(scout_link.transport==LINK_WIRED && (action==UI_PAIR_MODE || action==UI_PAIR_CONFIRM)){}   /* pairing is wireless only */
    else if(action==UI_PAIR_MODE)scout_link_set_mode(scout_link.mode==LINK_AUTO?LINK_CONFIRM:LINK_AUTO);
    else if(action==UI_PAIR_CONFIRM){if(scout_link.candidate)scout_link_confirm();else scout_link_pair_window();}
    else if(action==UI_PAIR_FORGET)scout_link_forget();
    else if(action==UI_OTA_START)(void)scout_link_ota_start(true);
    else if(action==UI_AUDIO_TOGGLE)scout_audio_enable(!scout_audio_enabled);
    else if(action==UI_AUDIO_LOW)scout_audio_test(0);
    else if(action==UI_AUDIO_HIGH)scout_audio_test(1);
    else if(action==UI_AUDIO_NEXT)scout_audio_set_pack((scout_audio_pack+1)%GEIGER_PACK_COUNT);
    else if(action==UI_AUDIO_PREV)scout_audio_set_pack((scout_audio_pack+GEIGER_PACK_COUNT-1)%GEIGER_PACK_COUNT);
    printf("SCOUT UI touch x=%d y=%d page=%u hold=%u\n",x,y,ui.page,ui.held);
}

#include "main_port.h"
