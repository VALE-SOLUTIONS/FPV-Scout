/* SPDX-License-Identifier: GPL-3.0-or-later
 * Waveshare ESP32-S3-Touch-LCD-1.69: ST7789V2 / CST816T. */
#include "scout_dual.h"
#include "features.h"
#include "draw.h"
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
static uint16_t *transfer;
static spi_device_handle_t lcd;
static i2c_master_dev_handle_t touch;
static bool touching;
static int64_t history_at[2],log_save_at,retry_at;

static void checkpoint(int64_t now,bool force) {
    bool preferences=ui.preferences_dirty,log=ui.log_dirty && (force || now>=log_save_at);
    if((!preferences && !log) || (!force && now<retry_at))return;
    nvs_handle_t h;esp_err_t error=nvs_open("scout_s3",NVS_READWRITE,&h);
    if(error==ESP_OK) {
        if(preferences)error=nvs_set_blob(h,"prefs_v1",&ui.preferences,sizeof(ui.preferences));
        if(error==ESP_OK && log)error=nvs_set_blob(h,"events_v1",&ui.log,sizeof(ui.log));
        if(error==ESP_OK)error=nvs_commit(h);
        nvs_close(h);
    }
    save_fault=error!=ESP_OK;
    if(save_fault) {retry_at=now+5000000;printf("SCOUT UI save error=%d\n",error);return;}
    if(preferences)ui.preferences_dirty=false;
    if(log) {ui.log_dirty=false;log_save_at=now+60000000;}
}
static void load_preferences(void) {
    ui_init(&ui);nvs_handle_t h;
    if(nvs_open("scout_s3",NVS_READONLY,&h)==ESP_OK) {
        ui_preferences_t saved;size_t size=sizeof(saved);
        if(nvs_get_blob(h,"prefs_v1",&saved,&size)==ESP_OK && size==sizeof(saved) && ui_preferences_valid(&saved))ui.preferences=saved;
        ui_log_t log;size=sizeof(log);
        if(nvs_get_blob(h,"events_v1",&log,&size)==ESP_OK && size==sizeof(log) && ui_log_valid(&log))ui.log=log;
        nvs_close(h);
    }
    if(++ui.log.boot==0)ui.log.boot=1;
    ui.log_dirty=true;ui.page=ui.preferences.startup;checkpoint(esp_timer_get_time(),true);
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
static void flush(void) {
    uint8_t col[]={0,0,0,239},row[]={0,20,1,43};
    command(0x2a,col,sizeof(col));command(0x2b,row,sizeof(row));command(0x2c,NULL,0);
    for(unsigned y=0;y<HEIGHT;y+=ROWS) {
        unsigned rows=HEIGHT-y<ROWS?HEIGHT-y:ROWS;
        memcpy(transfer,pixels+y*WIDTH,rows*WIDTH*2);
        spi_transaction_t t={.length=rows*WIDTH*16,.tx_buffer=transfer};ESP_ERROR_CHECK(spi_device_polling_transmit(lcd,&t));
    }
}
static void clear_plot(void) {
    memset(history,SCOUT_MISSING,sizeof(history));memset(peaks,SCOUT_MISSING,sizeof(peaks));
}
void scout_display_init(void) {
    load_preferences();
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
    rectangle(0,0,WIDTH,HEIGHT,BG);label(20,100,"FPV SCOUT",INK,2);label(20,132,"Starting local receiver...",TEAL,0);
    flush();gpio_set_level(15,1);
    output(13,0);vTaskDelay(pdMS_TO_TICKS(10));gpio_set_level(13,1);vTaskDelay(pdMS_TO_TICKS(80));
    i2c_master_bus_config_t config={.i2c_port=I2C_NUM_0,.sda_io_num=11,.scl_io_num=10,
        .clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
    i2c_master_bus_handle_t i2c;ESP_ERROR_CHECK(i2c_new_master_bus(&config,&i2c));
    i2c_device_config_t dev={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x15,.scl_speed_hz=400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(i2c,&dev,&touch));
}
void scout_display_history(const scout_sweep_t *s,bool remote) {
    int64_t now=esp_timer_get_time();unsigned band=remote?1:0;
    if(!remote)ui_observe(&ui,s,now);
    if(ui.held)return;
    shown[band]=*s;
    for(unsigned i=0;i<SCOUT_BINS;i++)if(s->level[i]>peaks[band][i])peaks[band][i]=s->level[i];
    if(now-history_at[band]<100000)return;
    history_at[band]=now;memmove(history[band][1],history[band][0],(HISTORY-1)*SCOUT_BINS);
    memcpy(history[band][0],s->level,SCOUT_BINS);
}
static void tap(int x,int y) {
    unsigned old_count=ui.log.count;
    if(ui_tap(&ui,x,y)==UI_PAGE_COUNT)clear_plot();
    printf("SCOUT UI touch x=%d y=%d page=%u hold=%u\n",x,y,ui.page,ui.held);
    checkpoint(esp_timer_get_time(),old_count && !ui.log.count);
}
void scout_display_update(const scout_sweep_t *local,const scout_sweep_t *remote,bool live) {
    uint8_t reg=0x02,data[5];bool down=false;int x=0,y=0;
    if(i2c_master_transmit_receive(touch,&reg,1,data,sizeof(data),15)==ESP_OK && (data[0]&15)==1) {
        x=((data[1]&15)<<8)|data[2];y=((data[3]&15)<<8)|data[4];down=x<WIDTH && y<HEIGHT;
    }
    if(down && !touching)tap(x,y);
    touching=down;
    if(!ui.held) {shown[0]=*local;shown[1]=*remote;}
    int64_t now=esp_timer_get_time();checkpoint(now,false);ui_render(local,live,now);flush();
}
unsigned scout_display_page(void) {return ui.page;}
void scout_display_record(unsigned kind,unsigned mhz,int level,const char *id,int64_t now) {ui_record(&ui,kind,mhz,level,id,now);}
void scout_display_command(const char *line) {
    unsigned page;int x,y;char extra;
    if(!strcmp(line,"UI REBOOT")) {checkpoint(esp_timer_get_time(),true);fflush(stdout);esp_restart();}
    if(sscanf(line,"UI TAP %d %d %c",&x,&y,&extra)==2)tap(x,y);
    else if(sscanf(line,"UI PAGE %u %c",&page,&extra)==1 && page<UI_PAGE_COUNT) {ui.page=page;ui.confirm_clear=false;}
    else if(!strcmp(line,"UI SAVE"))checkpoint(esp_timer_get_time(),true);
    else if(strcmp(line,"UI STATE")) {printf("SCOUT UI unknown command\n");return;}
    printf("UI STATE page=%u hold=%u view=%u peaks=%u threshold=%u startup=%u log=%"PRIu32" saved=%u boot=%"PRIu32
           " rid=%u ble=%u rid_window=%u rid_error=%d wifi_frames=%"PRIu32" ble_frames=%"PRIu32" control_passes=%"PRIu32" control_errors=%"PRIu32" free=%u\n",
           ui.page,ui.held,ui.preferences.view,ui.preferences.peaks,ui.preferences.threshold,ui.preferences.startup,ui.log.count,!save_fault,ui.log.boot,
           scout_features.rid_active,scout_features.ble_available,scout_features.ble_window,scout_features.rid_error,
           scout_features.wifi_frames,scout_features.ble_frames,scout_features.control_passes,scout_features.control_errors,
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}
