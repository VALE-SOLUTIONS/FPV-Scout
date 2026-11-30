/* SPDX-License-Identifier: GPL-3.0-or-later
 * Actual FPV Scout main UI, with S3 board and remote C5 receive backends. */
#pragma once
#include "dsps_fft2r.h"
#include "control_ddc.h"
#include "esp_wifi.h"
#include "cyd_wallpaper.h"
#include "../families/c5_c6_c61/scout_digital.h"
#include "../families/c5_c6_c61/composite/bench_hw.h"
#include <math.h>
#define SCOUT_S3_PORT 1
#define HALF_WORDS 16384
static uint32_t *DUMP_BUF;
static int64_t opt_last_t0;
static unsigned frequency_mhz=5800,rx_channel_mode;
static int rx_analog_filter,c5_khz_offset;
static bool rx_ready;
static int16_t spec_bins[256];
enum {GAIN_HARDWARE};
extern void force_rx_gain(int,int,int);
static void gain_apply(void){force_rx_gain(0,0,0);}
static void reply(const char *s){fputs(s,stdout);}
static int db100_u64(uint64_t value){return (int)lrint(1000*log10((double)(value?value:1)));}
static unsigned gain_mode=GAIN_HARDWARE;
static unsigned gain_max(void){return 0;}
static unsigned rx_bandwidth_phy_mode(unsigned mhz){return mhz;}
static int rx_bandwidth_dcap(unsigned mhz){return (int)mhz;}
static void prepare_rx(void){rx_ready=true;}
static const char *fast_capture(unsigned n,unsigned rate,uint32_t *elapsed) {
    if(frequency_mhz>3000){unsigned us=0;const char *error=scout_link_snapshot(frequency_mhz,n,rate,DUMP_BUF,&us,&opt_last_t0);*elapsed=us;return error;}
    const uint32_t *raw;int64_t start=esp_timer_get_time();
    if(rate!=1 || !scout_radio_snapshot(frequency_mhz,n,rate,&raw))return "ERR local capture\n";
    memcpy(DUMP_BUF,raw,n*sizeof(*raw));opt_last_t0=scout_radio_last_t0;
    *elapsed=(unsigned)(esp_timer_get_time()-start);return NULL;
}
static const char *spec_compute(unsigned rate,unsigned n,unsigned averages,int16_t *out,uint32_t *elapsed) {
    if(n!=256 || !averages || averages>32)return "ERR FFT size\n";
    const char *error=fast_capture(n*averages,rate,elapsed);if(error)return error;
    float sum[256]={0},fft[512] __attribute__((aligned(16)));
    for(unsigned a=0;a<averages;a++) {
        float mi=0,mq=0;const uint32_t *raw=DUMP_BUF+a*n;
        for(unsigned i=0;i<n;i++){mi+=control_i(raw[i]);mq+=control_q(raw[i]);}mi/=n;mq/=n;
        for(unsigned i=0;i<n;i++) {
            float w=(0.5f-0.5f*cosf(2*M_PI*i/n))/512;
            fft[2*i]=(control_i(raw[i])-mi)*w;fft[2*i+1]=(control_q(raw[i])-mq)*w;
        }
        dsps_fft2r_fc32(fft,n);dsps_bit_rev_fc32(fft,n);
        for(unsigned i=0;i<n;i++)sum[i]+=fft[2*i]*fft[2*i]+fft[2*i+1]*fft[2*i+1];
    }
    for(unsigned i=0;i<n;i++)out[(i+128)%256]=(int16_t)lrintf(1000*log10f(fmaxf(sum[i]/(averages*32768.0f),1e-12f)));
    return NULL;
}
static bool ddc_snapshot(unsigned source,unsigned count,unsigned div,unsigned decimation,int offset,uint32_t *elapsed,unsigned *got) {
    (void)source;(void)div;(void)decimation;(void)offset;
    const uint32_t *raw;int64_t start=esp_timer_get_time();
    if(count>1600 || !scout_radio_snapshot(frequency_mhz,count*8+129,6,&raw))return false;
    memcpy(DUMP_BUF,raw,(count*8+129)*4);control_ddc(DUMP_BUF,count);*got=count;
    *elapsed=(unsigned)(esp_timer_get_time()-start);return true;
}
#define sin_tab control_sine
#include "main_rf_decode.h"
/* This board has no SD slot or analog DAC. Preserve the original unavailable
 * states and retained log; external hardware support must precede enabling them. */
void cyd_wallpaper_init(void){}
void cyd_wallpaper_reload(void){}
void cyd_wallpaper_next_file(void){}
static cyd_wallpaper_mode_t port_wallpaper_mode=CYD_WALLPAPER_OFF;
cyd_wallpaper_mode_t cyd_wallpaper_mode(void){return port_wallpaper_mode;}
void cyd_wallpaper_next_mode(void){port_wallpaper_mode=(port_wallpaper_mode+1)%3;}
const char *cyd_wallpaper_status(void){return "S3: no SD card attached";}
bool cyd_wallpaper_active(void){return false;}
bool cyd_wallpaper_update(int64_t now){(void)now;return false;}
void cyd_wallpaper_row(uint16_t *row,int w,int h,int y){(void)row;(void)w;(void)h;(void)y;}
esp_err_t cyd_sd_access(esp_err_t (*action)(const char *,void *),void *ctx){(void)action;(void)ctx;return ESP_ERR_NOT_SUPPORTED;}
esp_err_t scout_bench_hw_open(size_t capacity,uint8_t **buffer){(void)capacity;*buffer=NULL;return ESP_ERR_NOT_SUPPORTED;}
esp_err_t scout_bench_hw_start(size_t length,uint8_t blank){(void)length;(void)blank;return ESP_ERR_NOT_SUPPORTED;}
esp_err_t scout_bench_hw_pause(void){return ESP_OK;}
esp_err_t scout_bench_hw_close(void){return ESP_OK;}
static bool injected;
static int injected_x,injected_y;
static unsigned device_page;
static bool device_landscape;
static bool device_down;
esp_err_t cyd_init_with_bus_hook(void (*setup)(void)){board_init();if(setup)setup();return ESP_OK;}
esp_err_t cyd_indicator_init(void){return ESP_OK;}
void cyd_indicator_rate(unsigned hz){(void)hz;}
void cyd_indicator_test(void){scout_audio_test(0);}
void cyd_reclaim_pins(void){}
bool cyd_frame_ready(void){return pixels!=NULL;}
void cyd_touch_calibrate(bool force){(void)force;/* Factory calibrated capacitive touch. */}
bool cyd_boot_pressed(void){return gpio_get_level(0)==0;}
static bool board_touch(int *x,int *y) {
    if(injected){injected=false;*x=injected_x;*y=injected_y;return true;}
    uint8_t reg=2,data[5];
    if(i2c_master_transmit_receive(touch,&reg,1,data,sizeof(data),15)!=ESP_OK || (data[0]&15)!=1)return false;
    int tx=((data[1]&15)<<8)|data[2],ty=((data[3]&15)<<8)|data[4];
    return scout_viewport(cyd_landscape(),tx,ty,x,y);
}
static bool port_settings_touch(int x,int y);
bool cyd_touch(int *x,int *y){return board_touch(x,y) && !port_settings_touch(*x,*y);}
#define scout_corner_inset port_corner_inset
#define scout_round port_round
#define scout_center port_center
#define scout_background port_background
#define scout_pill port_pill
#define scout_bg_label_t port_bg_label_t
#define scout_control_step main_control_step
#include "../families/c5_c6_c61/cyd_ui.h"
#undef scout_control_step
#undef scout_corner_inset
#undef scout_round
#undef scout_center
#undef scout_background
#undef scout_pill
#undef scout_bg_label_t
static bool port_settings_touch(int x,int y) {
    if(scout.page==SCOUT_SETTINGS && x>=176 && x<232 && y>=6 && y<34){device_landscape=cyd_landscape();scout_canvas_w=240;scout_canvas_h=320;device_page=UI_LINK;ui.page=UI_LINK;device_down=true;return true;}return false;
}
void scout_display_init(void) {
    DUMP_BUF=heap_caps_malloc(HALF_WORDS*8,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);ESP_ERROR_CHECK(DUMP_BUF?ESP_OK:ESP_ERR_NO_MEM);
    dsps_fft2r_init_fc32(NULL,256);cyd_ui_init();
}
void scout_display_tick(void) {
    if(device_page) {
        int x,y;bool down=board_touch(&x,&y);
        if(down && !device_down) {
            tap(x,y);device_page=ui.page;
            if(device_page!=UI_LINK && device_page!=UI_AUDIO){device_page=0;scout_canvas_w=device_landscape?320:240;scout_canvas_h=device_landscape?240:320;scout.touching=true;scout.dirty=true;}
        }
        device_down=down;return;
    }
    cyd_ui_step();
}
bool scout_display_packet_radio(void){return scout_features.rid_active;}
unsigned scout_display_page(void){return scout.page;}
void scout_display_record(unsigned kind,unsigned mhz,int level,const char *id,int64_t now){(void)kind;(void)mhz;(void)level;(void)id;(void)now;/* Main RID/control own the canonical signal log. */}
void scout_display_update(const scout_sweep_t *local,const scout_sweep_t *remote,bool live) {
    (void)remote;
    if(device_page){ui.page=device_page;ui_render(local,live,esp_timer_get_time());}
    else if(scout.page==SCOUT_SETTINGS){scout_round(176,6,56,28,7,CYD_RGB(27,38,54));cyd_label(180,12,"Device",CYD_WHITE,CYD_RGB(27,38,54),CYD_FONT_SMALL);}
    status_live=live || scout_link.online;status_paused=scout_features.rid_active && scout_link.paired;
    scout_battery_poll(esp_timer_get_time());
    flush();
}
void scout_display_command(const char *line) {
    int x,y;unsigned page;char trailing;
    if(sscanf(line,"UI TAP %d %d %c",&x,&y,&trailing)==2){injected=true;injected_x=x;injected_y=y;}
    else if(sscanf(line,"UI PAGE %u %c",&page,&trailing)==1 && page<UI_PAGE_COUNT) {
        device_page=0;scout_rid_stop();
        unsigned map[]={SCOUT_MENU,SCOUT_SPECTRUM,SCOUT_SPECTRUM,SCOUT_CONTROL,SCOUT_REMOTE_ID,SCOUT_SIGNAL_LOG,SCOUT_SETTINGS,SCOUT_SIGNAL_LOG,SCOUT_SETTINGS,SCOUT_SCAN_PAGE,SCOUT_SPECTRUM,SCOUT_BENCH,SCOUT_SIGNAL_CAL,SCOUT_SETTINGS};
        scout_open_page(map[page]);if(page==UI_LINK || page==UI_AUDIO){device_page=page;ui.page=page;}
    } else if(!strcmp(line,"UI REBOOT")){scout_log_store(&scout_log);esp_restart();}
    else if(!strcmp(line,"UI BATTERY")){printf("BATTERY mv=%d error=%d valid=%u\n",scout_battery.millivolts,scout_battery.error,scout_battery_valid(&scout_battery,esp_timer_get_time()));}
    else if(!strcmp(line,"UI FRAME")) {
        printf("SCOUT_FRAME 240 280\n");fflush(stdout);status_render();
        uint16_t row[240];for(unsigned y=0;y<280;y++){for(unsigned x=0;x<240;x++)row[x]=physical_pixel(x,y);fwrite(row,2,240,stdout);}fflush(stdout);return;
    } else if(sscanf(line,"UI SNAP %d %d %u %c",&x,&y,&page,&trailing)==3) {
        uint32_t elapsed=0;frequency_mhz=(unsigned)x;const char *error=fast_capture((unsigned)y,page,&elapsed);
        if(error)fputs(error,stdout);
        else printf("SNAP OK count=%d us=%lu t0=%lld crc=%08lx\n",y,(unsigned long)elapsed,(long long)opt_last_t0,(unsigned long)scout_crc32((uint8_t *)DUMP_BUF,y*4));
    } else if(cyd_ui_command(line))return;
    printf("UI STATE main=1 page=%u device=%u landscape=%u ready=%u rid=%u control_passes=%u control_errors=%u log=%u free=%u audio=%u audio_error=%d\n",
        scout.page,device_page,cyd_landscape(),scout.up,scout_features.rid_active,scout.control.passes,scout.control.errors,(unsigned)scout_log.count,
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),scout_audio_enabled,scout_audio_error);
}
