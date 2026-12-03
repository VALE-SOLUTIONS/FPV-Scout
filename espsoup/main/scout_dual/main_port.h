/* SPDX-License-Identifier: GPL-3.0-or-later
 * Actual SignalScout main UI, with S3 board and remote C5 receive backends. */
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
static unsigned device_parent;
static bool device_audio_back_link;
esp_err_t cyd_init_with_bus_hook(void (*setup)(void)){board_init();if(setup)setup();return ESP_OK;}
esp_err_t cyd_indicator_init(void){return ESP_OK;}
void cyd_indicator_rate(unsigned hz){(void)hz;}
void cyd_indicator_test(void){scout_audio_test(0);}
/* No colour LED or 180-degree flip on the S3 board; the shared UI still calls these. */
void cyd_indicator_signal(cyd_signal_t kind,unsigned rate_hz){(void)kind;(void)rate_hz;}
void cyd_indicator_enable(bool led,bool sound){(void)led;(void)sound;}
bool cyd_flipped(void){return false;}
void cyd_set_orientation(bool landscape,bool flipped){(void)flipped;cyd_set_landscape(landscape);}
void cyd_reclaim_pins(void){}
bool cyd_frame_ready(void){return pixels!=NULL;}
void cyd_touch_calibrate(bool force){(void)force;/* Factory calibrated capacitive touch. */}
bool cyd_boot_pressed(void){return gpio_get_level(0)==0;}
bool scout_display_touch_pending(void){
    bool down;portENTER_CRITICAL(&touch_mux);down=touch_visual.down;portEXIT_CRITICAL(&touch_mux);
    return injected || down || (touch_events && uxQueueMessagesWaiting(touch_events)>0);
}
static void port_swipe(unsigned kind,int x,int y);
static bool board_touch(int *x,int *y) {
    static bool release;
    if(release){release=false;return false;}
    if(injected){injected=false;*x=injected_x;*y=injected_y;release=true;return true;}
    touch_event_t event;
    if(!xQueueReceive(touch_events,&event,0))return false;
    release=true;feedback_x=event.x;feedback_y=event.y;feedback_until=esp_timer_get_time()+160000;
    bool valid=scout_viewport(cyd_landscape(),event.x,event.y,x,y);
    if(valid && event.kind!=SCOUT_GESTURE_TAP) {
        int ex,ey;
        if(scout_viewport(cyd_landscape(),event.end_x,event.end_y,&ex,&ey))port_swipe(scout_gesture_direction(ex-*x,ey-*y),*x,*y);
        return false;
    }
    if(valid && *x<76 && *y<44){*x=30;*y=20;}
    return valid;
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
static void port_open_device(unsigned page) {
    device_parent=scout.page;device_audio_back_link=false;
    scout_rid_suspend();device_landscape=cyd_landscape();scout_canvas_w=240;scout_canvas_h=320;
    device_page=page;ui.page=page;device_down=true;
}
static bool port_settings_touch(int x,int y) {
    int width=cyd_width();
    if(scout.page==SCOUT_MENU && x>=width/2+6 && x<width-12 &&
       y>=SCOUT_MENU_TOOL_Y(cyd_landscape())+SCOUT_MENU_TOOL_PITCH(cyd_landscape()) &&
       y<SCOUT_MENU_TOOL_Y(cyd_landscape())+SCOUT_MENU_TOOL_PITCH(cyd_landscape())+SCOUT_MENU_TOOL_H(cyd_landscape())) {
        port_open_device(UI_AUDIO);return true;
    }
    if(scout.page!=SCOUT_SETTINGS)return false;
    if(cyd_landscape() && x>=240 && x<width-8 && y>=6 && y<34){port_open_device(UI_AUDIO);return true;}
    if((x>=176 && x<232 && y>=6 && y<34) ||
       (x>=16 && x<width-16 && y>=SCOUT_CALIBRATE_Y && y<SCOUT_CALIBRATE_Y+SCOUT_SETTING_H)) {
        port_open_device(UI_LINK);return true;
    }
    if(x>=16 && x<width-16 && y>=SCOUT_WALLPAPER_Y && y<SCOUT_WALLPAPER_Y+SCOUT_SETTING_H) {
        scout_open_page(SCOUT_SIGNAL_LOG);return true;
    }
    if(x>=16 && x<width-16 && y>=SCOUT_TEST_LED_PORTRAIT_Y && y<SCOUT_TEST_LED_PORTRAIT_Y+SCOUT_SETTING_H) {
        port_open_device(UI_AUDIO);return true;
    }
    return false;
}
static void port_swipe(unsigned kind,int x,int y) {
    (void)x;(void)y;
    if(kind==SCOUT_GESTURE_RIGHT) {
        if(device_page) {
            if(device_page==UI_AUDIO && device_audio_back_link){device_page=ui.page=UI_LINK;}
            else {device_page=0;scout_canvas_w=device_landscape?320:240;scout_canvas_h=device_landscape?240:320;scout_open_page(device_parent);}
        } else if(scout.tuner_open)scout_tuner_input(30,20);
        else if(scout.page==SCOUT_SIGNAL_LOG)scout_log_input(30,20);
        else if(scout.page==SCOUT_SIGNAL_CAL)scout_cal_input(30,20);
        else if(scout.video_full)scout_toggle_fullscreen();
        else if(scout.page!=SCOUT_MENU)scout_navigation_action(SCOUT_NAV_MENU);
    } else if(!device_page && kind==SCOUT_GESTURE_LEFT && scout.page==SCOUT_SPECTRUM)scout_navigation_action(SCOUT_NAV_RIGHT);
    else if(!device_page && scout.page==SCOUT_SIGNAL_LOG && scout.log_selection<0 && !scout.log_clear_confirm) {
        if(kind==SCOUT_GESTURE_UP && (scout.log_page+1)*SCOUT_LOG_ROWS(HEIGHT)<scout_log.count)scout.log_page++;
        if(kind==SCOUT_GESTURE_DOWN && scout.log_page)scout.log_page--;
    }
    scout.dirty=true;
}
static void touch_feedback_prepare(void) {
    int sx,sy,ex,ey;bool down;int64_t at,now=esp_timer_get_time();
    portENTER_CRITICAL(&touch_mux);
    down=touch_visual.down;at=touch_visual.at;sx=touch_visual.sx;sy=touch_visual.sy;ex=touch_visual.x;ey=touch_visual.y;
    portEXIT_CRITICAL(&touch_mux);
    if(now<feedback_preview_until){down=true;at=now;sx=feedback_preview.x;sy=feedback_preview.y;ex=feedback_preview.end_x;ey=feedback_preview.end_y;}
    touch_hint="";
    feedback_visible=(down && now-at<120000) || now<feedback_until;
    if(!feedback_visible)return;
    if(down){feedback_x=ex;feedback_y=ey;}
    int x,y,lx,ly;
    if(!scout_viewport(cyd_landscape(),sx,sy,&x,&y)){feedback_visible=false;return;}
    shade_x=x-20;shade_y=y-16;shade_w=40;shade_h=32;shade_alpha=48;
    if(x<76 && y<44){shade_x=4;shade_y=4;shade_w=72;shade_h=36;}
    else if(device_page) {
        const int audio_rows[]={64,116,184,226,1000},link_rows[]={64,174,218,278,1000};
        const int *rows=device_page==UI_AUDIO?audio_rows:link_rows;
        for(unsigned i=0;i<4;i++){int height=i==0?44:device_page==UI_AUDIO && i==1?50:32;if(y>=rows[i] && y<rows[i]+height){shade_x=12;shade_y=rows[i];shade_w=216;shade_h=height;break;}}
    } else if(scout.page==SCOUT_MENU) {
        int pitch=SCOUT_ALL_ROW_PITCH(cyd_landscape()),tool_y=SCOUT_MENU_TOOL_Y(cyd_landscape()),tool_pitch=SCOUT_MENU_TOOL_PITCH(cyd_landscape());
        if(y>=SCOUT_ALL_ROW_Y && y<SCOUT_ALL_ROW_Y+4*pitch){shade_x=16;shade_y=SCOUT_ALL_ROW_Y+(y-SCOUT_ALL_ROW_Y)/pitch*pitch;shade_w=WIDTH-32;shade_h=SCOUT_ALL_ROW_H(cyd_landscape());}
        else if(y>=tool_y){shade_x=x<WIDTH/2?16:WIDTH/2+6;shade_y=tool_y+(y-tool_y)/tool_pitch*tool_pitch;shade_w=WIDTH/2-22;shade_h=SCOUT_MENU_TOOL_H(cyd_landscape());}
    } else if(scout.page==SCOUT_SETTINGS) {
        const int rows[]={44,82,118,154,190,232,270};
        for(unsigned i=0;i<7;i++)if(y>=rows[i] && y<rows[i]+32){shade_x=16;shade_y=rows[i];shade_w=WIDTH-32;shade_h=32;break;}
    } else if(scout.page==SCOUT_SPECTRUM && y>=SCOUT_SPEC_Y && y<SCOUT_BUTTON_Y) {
        shade_x=12;shade_y=SCOUT_SPEC_Y;shade_w=WIDTH-24;shade_h=SCOUT_BUTTON_Y-SCOUT_SPEC_Y-8;
    } else if(y>=SCOUT_BUTTON_Y){shade_x=x<WIDTH/2?12:WIDTH/2+6;shade_y=SCOUT_BUTTON_Y;shade_w=WIDTH/2-18;shade_h=32;}
    else if(scout.page==SCOUT_SIGNAL_LOG && y>=SCOUT_LOG_ROW_Y){shade_x=12;shade_y=SCOUT_LOG_ROW_Y+(y-SCOUT_LOG_ROW_Y)/SCOUT_LOG_ROW_H*SCOUT_LOG_ROW_H;shade_w=WIDTH-24;shade_h=32;}
    if(scout_viewport(cyd_landscape(),ex,ey,&lx,&ly)) {
        int dx=lx-x,dy=ly-y,motion=abs(dx)>abs(dy)?abs(dx):abs(dy);
        if(motion>12){shade_alpha=48+(unsigned)(motion>80?80:motion)/2;}
        unsigned direction=scout_gesture_direction(dx,dy);
        if(direction==SCOUT_GESTURE_RIGHT){touch_hint=scout.page==SCOUT_MENU && !device_page?"Home":"Back";shade_x=0;shade_y=0;shade_w=dx<WIDTH?dx:WIDTH;shade_h=HEIGHT;}
        else if(direction==SCOUT_GESTURE_LEFT && scout.page==SCOUT_SPECTRUM && !device_page)touch_hint="Band";
        else if(direction==SCOUT_GESTURE_UP && scout.page==SCOUT_SIGNAL_LOG)touch_hint="Next";
        else if(direction==SCOUT_GESTURE_DOWN && scout.page==SCOUT_SIGNAL_LOG)touch_hint="Prev";
    }
}
void scout_display_init(void) {
    DUMP_BUF=heap_caps_malloc(HALF_WORDS*8,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);ESP_ERROR_CHECK(DUMP_BUF?ESP_OK:ESP_ERR_NO_MEM);
    dsps_fft2r_init_fc32(NULL,256);cyd_ui_init();
}
void scout_display_input(void) {
    if(device_page) {
        int x,y;bool down=board_touch(&x,&y);
        if(down && !device_down) {
            unsigned before=ui.page;
            if(before==UI_AUDIO && !device_audio_back_link && x<76 && y<44)ui.page=UI_HOME;
            else tap(x,y);
            if(before==UI_LINK && ui.page==UI_AUDIO)device_audio_back_link=true;
            device_page=ui.page;
            if(device_page!=UI_LINK && device_page!=UI_AUDIO){device_page=0;scout_canvas_w=device_landscape?320:240;scout_canvas_h=device_landscape?240:320;scout_open_page(device_parent);scout.touching=true;scout.dirty=true;}
        }
        device_down=down;return;
    }
    scout_input();
}
void scout_display_tick(void){if(!device_page)cyd_ui_step();}
bool scout_display_packet_radio(void){return scout_features.rid_active;}
unsigned scout_display_page(void){return scout.page;}
void scout_display_record(unsigned kind,unsigned mhz,int level,const char *id,int64_t now){(void)kind;(void)mhz;(void)level;(void)id;(void)now;/* Main RID/control own the canonical signal log. */}
void scout_display_update(const scout_sweep_t *local,const scout_sweep_t *remote,bool live) {
    (void)remote;
    if(!device_page && scout.dirty) {
        int64_t now=esp_timer_get_time();
        if(scout.tuner_open)scout_draw_tuner();
        else switch(scout.page) {
            case SCOUT_MENU:scout_draw_all(now);break;
            case SCOUT_SCAN_PAGE:scout_draw(now);break;
            case SCOUT_SETTINGS:scout_draw_settings();break;
            case SCOUT_CONTROL:scout_draw_control(false);break;
            case SCOUT_REMOTE_ID:scout_draw_remote_id(now);break;
            case SCOUT_SIGNAL_LOG:scout_draw_signal_log(now);break;
            case SCOUT_SIGNAL_CAL:scout_draw_calibration(now);break;
            case SCOUT_SPECTRUM:scout_draw_spectrum_page(now);break;
            case SCOUT_BENCH:scout_draw_bench(now);break;
        }
    }
    if(device_page){ui.page=device_page;ui_render(local,live,esp_timer_get_time());}
    else if(scout.page==SCOUT_SETTINGS) {
        uint16_t bg=CYD_RGB(10,14,20),button=CYD_RGB(27,38,54),ink=CYD_RGB(238,243,250);
        scout_round(176,6,56,28,7,button);cyd_label(186,12,"Link",ink,button,CYD_FONT_SMALL);
        if(cyd_landscape()){scout_round(240,6,72,28,7,button);cyd_label(254,12,"Sound",ink,button,CYD_FONT_SMALL);}
        const char *labels[]={"Signal Log","C5 connection","Geiger sound"};
        int ys[]={SCOUT_WALLPAPER_Y,SCOUT_CALIBRATE_Y,SCOUT_TEST_LED_PORTRAIT_Y};
        for(unsigned i=0;i<3;i++) {
            if(ys[i]+SCOUT_SETTING_H>HEIGHT-15)continue;
            cyd_fill(12,ys[i]-2,WIDTH-24,SCOUT_SETTING_H+4,bg);
            scout_round(16,ys[i],WIDTH-32,SCOUT_SETTING_H,9,button);
            scout_center(16,ys[i]+8,WIDTH-32,labels[i],ink,button);
        }
        cyd_fill(0,HEIGHT-14,WIDTH,14,bg);
        cyd_label(16,HEIGHT-13,"Swipe right: Back",CYD_RGB(145,161,182),bg,CYD_FONT_SMALL);
    }
    /* Holding BOOT on the C5 opens its update window: send the stored image once per window. */
    static bool ota_window_used;
    if(!scout_link.c5_window)ota_window_used=false;
    else if(!ota_window_used && scout_link.ota_state!=LINK_OTA_RECEIVING) {
        ota_window_used=true;
        if(device_page!=UI_LINK)port_open_device(UI_LINK);
        (void)scout_link_ota_start(false);
    }
    status_live=live || scout_link.online;status_paused=scout_features.rid_active && scout_link.paired;
    scout_battery_poll(esp_timer_get_time());
#if CONFIG_SCOUT_BOARD_AMOLED206
    scout_voice_poll(esp_timer_get_time(),scout_battery.millivolts,
        scout_battery_valid(&scout_battery,esp_timer_get_time()),scout_link.paired,
        scout_link.online,scout.scan.mode==FPV_LOCK,scout.digital.shown.kind!=0,
        scout.control.elrs_hops>=2 || scout.control.dji_matches>=2,scout_rid_recent(esp_timer_get_time())>0);
#endif
    flush();
}
void scout_display_command(const char *line) {
    int x,y,ex,ey;unsigned page;char trailing;
#if CONFIG_SCOUT_BOARD_AMOLED206
    if(!strcmp(line,"UI VOICE 1")){scout_voice_enable(true);}
    else if(!strcmp(line,"UI VOICE 0")){scout_voice_enable(false);}
    else if(!strcmp(line,"UI VOICE TEST")){scout_voice_test();}
    else if(!strcmp(line,"UI VOICE?")){printf("VOICE enabled=%u error=%d played=%u dropped=%u\n",scout_voice_enabled,scout_audio_error,scout_voice_played,scout_voice_dropped);}
    else
#endif
    if(sscanf(line,"UI TAP %d %d %c",&x,&y,&trailing)==2){injected=true;injected_x=x;injected_y=y;}
    else if(sscanf(line,"UI PREVIEW %d %d %d %d %c",&x,&y,&ex,&ey,&trailing)==4 && x>=0 && x<PANEL_W && ex>=0 && ex<PANEL_W && y>=0 && y<PANEL_H && ey>=0 && ey<PANEL_H) {
        feedback_preview=(touch_event_t){.x=x,.y=y,.end_x=ex,.end_y=ey};feedback_preview_until=esp_timer_get_time()+2000000;
    }
    else if(sscanf(line,"UI SWIPE %d %d %d %d %c",&x,&y,&ex,&ey,&trailing)==4 && x>=0 && x<WIDTH && ex>=0 && ex<WIDTH && y>=0 && y<HEIGHT && ey>=0 && ey<HEIGHT) {
        port_swipe(scout_gesture_direction(ex-x,ey-y),x,y);
    }
    else if(sscanf(line,"UI PAGE %u %c",&page,&trailing)==1 && page<UI_PAGE_COUNT) {
        device_page=0;scout_rid_stop();
        unsigned map[]={SCOUT_MENU,SCOUT_SPECTRUM,SCOUT_SPECTRUM,SCOUT_CONTROL,SCOUT_REMOTE_ID,SCOUT_SIGNAL_LOG,SCOUT_SETTINGS,SCOUT_SIGNAL_LOG,SCOUT_SETTINGS,SCOUT_SCAN_PAGE,SCOUT_SPECTRUM,SCOUT_BENCH,SCOUT_SIGNAL_CAL,SCOUT_SETTINGS};
        scout_open_page(map[page]);if(page==UI_LINK || page==UI_AUDIO)port_open_device(page);
    } else if(!strcmp(line,"UI REBOOT")){scout_log_store(&scout_log);esp_restart();}
    else if(!strcmp(line,"UI BATTERY")){
#if CONFIG_SCOUT_BOARD_AMOLED206
        printf("BATTERY mv=%d error=%d valid=%u percent=%d\n",scout_battery.millivolts,scout_battery.error,scout_battery_valid(&scout_battery,esp_timer_get_time()),scout_battery.percent);
#else
        printf("BATTERY mv=%d error=%d valid=%u\n",scout_battery.millivolts,scout_battery.error,scout_battery_valid(&scout_battery,esp_timer_get_time()));
#endif
    }
    else if(!strcmp(line,"UI FRAME")) {
        printf("SCOUT_FRAME %d %d\n",PANEL_W,PANEL_H);fflush(stdout);status_render();
        uint16_t row[PANEL_W];for(unsigned y=0;y<PANEL_H;y++){for(unsigned x=0;x<PANEL_W;x++)row[x]=physical_pixel(x,y);fwrite(row,2,PANEL_W,stdout);}fflush(stdout);return;
    } else if(sscanf(line,"UI SNAP %d %d %u %c",&x,&y,&page,&trailing)==3) {
        uint32_t elapsed=0;frequency_mhz=(unsigned)x;const char *error=fast_capture((unsigned)y,page,&elapsed);
        if(error)fputs(error,stdout);
        else printf("SNAP OK count=%d us=%lu t0=%lld crc=%08lx\n",y,(unsigned long)elapsed,(long long)opt_last_t0,(unsigned long)scout_crc32((uint8_t *)DUMP_BUF,y*4));
    } else if(cyd_ui_command(line))return;
    printf("UI STATE main=1 page=%u device=%u landscape=%u ready=%u rid=%u control_passes=%u control_errors=%u log=%u free=%u audio=%u audio_error=%d pack=%u\n",
        scout.page,device_page,cyd_landscape(),scout.up,scout_features.rid_active,scout.control.passes,scout.control.errors,(unsigned)scout_log.count,
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),scout_audio_enabled,scout_audio_error,scout_audio_pack);
}
