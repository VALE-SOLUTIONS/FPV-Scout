/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "ui_state.h"
#include "features.h"
#include "link.h"
#include "main_canvas.h"
#include "geiger.h"
#include <stdio.h>
#define HISTORY 48
static ui_state_t ui;
static int8_t history[2][HISTORY][SCOUT_BINS],peaks[2][SCOUT_BINS];
static scout_sweep_t shown[2];
static bool save_fault;
#define INK rgb(231,240,250)
#define MUTED rgb(122,144,165)
#define TEAL rgb(43,212,180)
#define AMBER rgb(247,175,73)
#define PANEL rgb(18,29,43)
#define BG rgb(7,15,25)
static const char *const ui_page_names[]={"Main Menu","Spectrum","Dual band","Control links","Remote ID","Signal log","Settings","Signal detail","C5 link","Analog Video","Digital Video","Composite","Signal Calibration","Geiger sound"};
static const char *const ui_kind_names[]={"RF activity","Likely ELRS","DJI-like timing","RID / Wi-Fi","RID / Bluetooth"};
static const char *const ui_views[]={"TRACE","WATERFALL","BOTH"};
static void button(int x,int y,int w,const char *text,bool active) {
    box(x,y,w,32,active?rgb(22,83,79):PANEL);centered(x+w/2,y+8,text,active?TEAL:INK,0);
}
static void header(const char *title,const char *subtitle) {
    box(12,10,45,32,PANEL);centered(34,18,"HOME",MUTED,0);
    label(68,11,title,INK,1);label(14,43,subtitle,MUTED,0);
}
static void footer(void) {
    button(10,242,66,ui.held?"RESUME":"HOLD",ui.held);
    button(86,242,66,"VIEW",false);button(162,242,68,"CLEAR",false);
}
static uint16_t heat(int level,int floor) {
    if(level==SCOUT_MISSING)return rgb(15,21,31);
    int v=(level-(floor==SCOUT_MISSING?-90:floor-6))*9;
    if(v<0)v=0;
    if(v>255)v=255;
    return rgb(v>130?(v-130)*2:0,v,v<128?60+v:255-v);
}
static int plot_y(int value,int y,int h) {
    int result=y+h-1-(value+100)*(h-1)/100;
    return result<y?y:result>=y+h?y+h-1:result;
}
static void plot(const scout_sweep_t *s,int x,int y,int w,int h,unsigned band,bool trace,bool waterfall) {
    box(x,y,w,h,rgb(10,23,34));
    uint16_t accent=band?AMBER:TEAL;
    if(waterfall) {
        int floor=ui_floor(s);
        for(int row=0;row<h;row++)for(unsigned bin=0;bin<SCOUT_BINS;bin++)
            rectangle(x+bin*w/SCOUT_BINS,y+row,2,1,heat(history[band][row*HISTORY/h][bin],floor));
    }
    if(trace) {
        for(int level=-80;level<=-20;level+=20)rectangle(x,plot_y(level,y,h),w,1,rgb(29,45,59));
        for(unsigned bin=0;bin<SCOUT_BINS;bin++) {
            int xx=x+bin*w/SCOUT_BINS;
            if(s->level[bin]!=SCOUT_MISSING) {
                int yy=plot_y(s->level[bin],y,h);rectangle(xx,yy,2,waterfall?2:y+h-yy,accent);
            }
            if(ui.preferences.peaks && peaks[band][bin]!=SCOUT_MISSING)
                rectangle(xx,plot_y(peaks[band][bin],y,h),2,1,rgb(220,173,85));
        }
    }
}
static void peak_label(const scout_sweep_t *s,int y) {
    char line[64];int peak=scout_peak(s),floor=ui_floor(s);
    if(peak>=0)snprintf(line,sizeof(line),"%u MHz",scout_bin_mhz(s,(unsigned)peak));
    else snprintf(line,sizeof(line),"No samples");
    label(16,y,line,INK,2);
    if(peak>=0 && floor!=SCOUT_MISSING)snprintf(line,sizeof(line),"%d dBFS / +%d dB over floor",s->level[peak],s->level[peak]-floor);
    else snprintf(line,sizeof(line),"Waiting for a valid sweep");
    label(17,y+25,line,MUTED,0);
}
static void render_home(const scout_sweep_t *local) {
    (void)local;
    const char *control=scout_features.elrs_hops>=2?"Likely ELRS":scout_features.dji_matches>=2?"DJI-like activity":"";
    char remote[32]="";unsigned recent=0;
    for(unsigned i=0;i<4;i++)if(scout_features.aircraft[i].seen)recent++;
    if(recent)snprintf(remote,sizeof(remote),"%u recent %s",recent,recent==1?"report":"reports");
    const char *const results[]={"","",control,remote};
    scout_home_render("1.19.0",scout_link.online?"Sweeping control links":"Waiting for C5 receiver",results);
}
static void render_spectrum(const scout_sweep_t *s,bool control) {
    header(control?"CONTROL LINKS":"SPECTRUM",ui.held?"Plot held / receiver continues":"2400-2484 MHz / passive RX");
    if(control) {
        char line[64];
        bool elrs=scout_features.elrs_hops>=2,dji=scout_features.dji_matches>=2;
        box(12,64,216,43,PANEL);label(20,69,elrs?"Likely ExpressLRS":"LoRa pattern search",elrs?TEAL:INK,1);
        snprintf(line,sizeof(line),elrs?"SF%u / %u MHz / score %u":"Require repeat chirps on 2 hops",
                 scout_features.elrs_sf,scout_features.elrs_mhz,scout_features.elrs_score);
        label(20,90,line,MUTED,0);
        box(12,113,216,43,PANEL);label(20,118,dji?"DJI-like OFDM timing":"OFDM timing search",dji?AMBER:INK,1);
        snprintf(line,sizeof(line),dji?"%u MHz / score %u / likely":"Experimental waveform matches",scout_features.dji_mhz,scout_features.dji_score);
        label(20,139,line,MUTED,0);
        plot(s,14,164,212,62,0,ui.preferences.view!=1,ui.preferences.view!=0);
        label(15,228,"2400",MUTED,0);label(196,228,"2484",MUTED,0);
    } else {
        peak_label(s,64);
        bool both=ui.preferences.view==2;
        if(both) {plot(s,14,117,212,61,0,true,false);plot(s,14,183,212,40,0,false,true);}
        else plot(s,14,117,212,106,0,ui.preferences.view==0,ui.preferences.view==1);
        label(15,225,"2400 MHz",MUTED,0);label(170,225,"2484 MHz",MUTED,0);
    }
    footer();
}
static void render_dual(bool remote_live) {
    header("DUAL BAND",ui.held?"Plots held / receivers continue":"Independent radios / UART link");
    for(unsigned band=0;band<2;band++) {
        int y=64+86*band;char line[64];bool live=!band || remote_live;const scout_sweep_t *s=&shown[band];
        box(12,y,216,80,PANEL);label(20,y+5,band?"5.8 GHz / C5":"2.4 GHz / S3",band?AMBER:TEAL,1);
        int peak=scout_peak(s);
        if(live && peak>=0)snprintf(line,sizeof(line),"%u MHz   %d dBFS",scout_bin_mhz(s,(unsigned)peak),s->level[peak]);
        else snprintf(line,sizeof(line),band?"C5 not connected":"No valid RF samples");
        label(20,y+27,line,MUTED,0);
        if(live)plot(s,20,y+45,200,29,band,ui.preferences.view!=1,ui.preferences.view!=0);
    }
    footer();
}
static void render_remote(int64_t now) {
    const feature_state_t *f=&scout_features;char line[64];
    snprintf(line,sizeof(line),f->ble_window?"Bluetooth LE / passive listening":"Wi-Fi channel %u / passive RX",f->rid_channel);
    header("REMOTE ID",line);
    unsigned count=0;
    for(unsigned i=0;i<4;i++) {
        if(!f->aircraft[i].seen || now-f->aircraft[i].seen>=30000000)continue;
        const feature_rid_packet_t *p=&f->aircraft[i].packet;int y=63+count*41;count++;
        box(12,y,216,37,PANEL);label(20,y+3,p->id[0]?p->id:"ID not in this report",INK,0);
        const char *name=p->transport==3?"BLE":p->transport==2?"Wi-Fi NAN":"Wi-Fi Beacon";
        snprintf(line,sizeof(line),"%s  %d dBm  %lus",name,p->rssi,(unsigned long)((now-f->aircraft[i].seen)/1000000));
        label(20,y+19,line,MUTED,0);
    }
    if(!count) {
        centered(120,100,"Listening for Remote ID",INK,1);centered(120,130,"No recent broadcast reports",MUTED,0);
        centered(120,156,"Wi-Fi Beacon / NAN + BLE",TEAL,0);
    }
    snprintf(line,sizeof(line),"Wi-Fi %lu   BLE %lu",(unsigned long)f->wifi_frames,(unsigned long)f->ble_frames);
    label(16,235,line,MUTED,0);
    label(16,254,f->ble_available?"2s Wi-Fi / 2s BLE listening":"Bluetooth unavailable / Wi-Fi RX",f->ble_available?TEAL:AMBER,0);
}
static void render_log(void) {
    char line[64];snprintf(line,sizeof(line),"%lu entries / autosave every 60s",(unsigned long)ui.log.count);header("SIGNAL LOG",line);
    if(!ui.log.count){centered(120,110,"No saved observations",INK,1);centered(120,143,"Repeated activity is logged",MUTED,0);}
    for(unsigned row=0;row<4;row++) {
        unsigned at=ui.log_page*4+row;if(at>=ui.log.count)break;
        const ui_entry_t *e=&ui.log.entry[at];int y=55+44*row;
        box(12,y+5,216,37,PANEL);label(20,y+7,ui_kind_names[e->kind],INK,0);
        if(e->mhz)snprintf(line,sizeof(line),"%u MHz  %d %s / %lux",e->mhz,e->level,e->kind>=UI_RID_WIFI?"dBm":"dBFS",(unsigned long)e->hits);
        else snprintf(line,sizeof(line),"Bluetooth LE  %d dBm / %lux",e->level,(unsigned long)e->hits);
        label(20,y+23,line,MUTED,0);
    }
    button(10,242,66,"PREV",false);button(86,242,66,"NEXT",false);button(162,242,68,"CLEAR",false);
}
static void render_detail(void) {
    header("SIGNAL DETAIL","Tap HOME to return to the log");
    if(ui.selection>=ui.log.count)return;
    const ui_entry_t *e=&ui.log.entry[ui.selection];char line[80];
    label(17,70,ui_kind_names[e->kind],TEAL,1);
    if(e->mhz)snprintf(line,sizeof(line),"%u MHz   %d %s",e->mhz,e->level,e->kind>=UI_RID_WIFI?"dBm":"dBFS");
    else snprintf(line,sizeof(line),"Bluetooth LE / %d dBm",e->level);
    label(17,99,line,INK,1);
    if(e->id[0])label(17,128,e->id,INK,0);
    snprintf(line,sizeof(line),"First: boot %lu / %lus",(unsigned long)e->first_boot,(unsigned long)e->first_s);label(17,159,line,MUTED,0);
    snprintf(line,sizeof(line),"Last: boot %lu / %lus",(unsigned long)e->last_boot,(unsigned long)e->last_s);label(17,183,line,MUTED,0);
    snprintf(line,sizeof(line),"%lu repeated observations",(unsigned long)e->hits);label(17,214,line,TEAL,0);
}
static void render_settings(void) {
    header("SETTINGS",save_fault?"Save failed / retry pending":"Preferences saved on device");
    char line[64];
    for(unsigned row=0;row<5;row++) {
        int y=56+36*row;box(12,y,216,31,PANEL);
        if(row==0)snprintf(line,sizeof(line),"Start: %s",ui_page_names[ui.preferences.startup]);
        if(row==1)snprintf(line,sizeof(line),"Graph: %s",ui_views[ui.preferences.view]);
        if(row==2)snprintf(line,sizeof(line),"Peak hold: %s",ui.preferences.peaks?"ON":"OFF");
        if(row==3)snprintf(line,sizeof(line),"Log threshold: +%u dB",ui.preferences.threshold);
        if(row==4)snprintf(line,sizeof(line),"Clear saved signal history");
        label(22,y+7,line,row==4?AMBER:INK,0);
    }
    button(16,242,208,"C5 LINK SETTINGS",false);
    button(16,280,208,"GEIGER SOUND",false);
}
static void device_text(int x,int y,const char *text,uint16_t color,cyd_font_t font) {
    cyd_label(x,y,text,color,CYD_RGB(10,14,20),font);
}
static void device_header(const char *title,const char *subtitle) {
    cyd_fill(0,0,WIDTH,HEIGHT,CYD_RGB(10,14,20));
    scout_round(8,6,58,28,7,CYD_RGB(27,38,54));
    scout_center(8,11,58,"Back",CYD_RGB(238,243,250),CYD_RGB(27,38,54));
    device_text(78,8,title,CYD_RGB(238,243,250),CYD_FONT_TITLE);device_text(16,43,subtitle,CYD_RGB(145,161,182),CYD_FONT_SMALL);
}
static void device_button(int x,int y,int w,const char *text,bool active) {
    uint16_t bg=active?CYD_RGB(17,48,44):CYD_RGB(27,38,54);
    scout_round(x,y,w,32,8,bg);scout_center(x,y+7,w,text,active?CYD_RGB(64,218,190):CYD_RGB(238,243,250),bg);
}
static void render_audio(void) {
#if CONFIG_SCOUT_BOARD_AMOLED206
    device_header("Audio","Signal clicks and voice warnings");
#else
    device_header("Geiger sound","Different pitch for each band");
#endif
    scout_round(12,64,216,44,8,CYD_RGB(27,38,54));
    cyd_label(22,68,"Signal clicks",CYD_RGB(145,161,182),CYD_RGB(27,38,54),CYD_FONT_SMALL);
    cyd_label(22,85,scout_audio_enabled?"On":"Muted",CYD_RGB(64,218,190),CYD_RGB(27,38,54),CYD_FONT_UI);
    scout_round(12,116,216,50,8,CYD_RGB(27,38,54));
    cyd_label(22,120,"Sound pack",CYD_RGB(145,161,182),CYD_RGB(27,38,54),CYD_FONT_SMALL);
    scout_center(16,140,208,geiger_pack_names[scout_audio_pack],CYD_RGB(64,218,190),CYD_RGB(27,38,54));
    cyd_label(25,140,"<",CYD_WHITE,CYD_RGB(27,38,54),CYD_FONT_UI);
    cyd_label(205,140,">",CYD_WHITE,CYD_RGB(27,38,54),CYD_FONT_UI);
    device_button(16,184,208,"Preview 2.4 GHz / low",false);device_button(16,226,208,"Preview 5.8 GHz / high",false);
#if CONFIG_SCOUT_BOARD_AMOLED206
    device_button(16,270,140,scout_voice_enabled?"Voice: On":"Voice: Off",scout_voice_enabled);
    device_button(162,270,62,"Test",false);
#else
    device_text(18,270,geiger_pack_descriptions[scout_audio_pack],CYD_RGB(145,161,182),CYD_FONT_SMALL);
    device_text(18,289,"More contrast / faster repeats",CYD_RGB(64,218,190),CYD_FONT_SMALL);
#endif
    if(scout_audio_error)device_text(18,307,"Audio unavailable",CYD_YELLOW,CYD_FONT_SMALL);
}
static void render_link(void) {
    char line[64];const bool wired=scout_link.transport==LINK_WIRED;
    device_header("C5 Link",wired?"Wired: radios receive only":"Power both within 3 seconds");
    const uint16_t panel=CYD_RGB(27,38,54),muted=CYD_RGB(145,161,182),teal=CYD_RGB(64,218,190);
    scout_round(12,64,104,44,8,panel);scout_round(124,64,104,44,8,panel);
    cyd_label(22,68,"Connection",muted,panel,CYD_FONT_SMALL);cyd_label(22,85,wired?"Wired":"Wireless",teal,panel,CYD_FONT_UI);
    cyd_label(134,68,"Pairing",muted,panel,CYD_FONT_SMALL);
    cyd_label(134,85,scout_link.mode==LINK_AUTO?"Auto":"Confirm",wired?muted:teal,panel,CYD_FONT_UI);
    const char *state=wired?(scout_link.online?"Wired: connected":"Wired: no C5 on wire"):
        scout_link.online?"Connected":scout_link.paired?"Saved / reconnecting":scout_link.pairing?"Pairing...":scout_link.candidate?"Nearby C5 found":"Waiting for C5";
    device_text(18,119,state,CYD_RGB(238,243,250),CYD_FONT_UI);
    if(wired)device_text(18,144,"TX43 to C5 RX, C5 TX to RX44",muted,CYD_FONT_SMALL);
    else {
        const uint8_t *mac=scout_link.candidate?scout_link.candidate_mac:scout_link.peer;
        snprintf(line,sizeof(line),"%02X:%02X:%02X:%02X:%02X:%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
        device_text(18,144,line,muted,CYD_FONT_SMALL);
    }
    device_button(16,174,208,wired?"Pairing: wireless only":scout_link.pairing?"Pairing...":scout_link.candidate?"Confirm this C5":"Open pairing window",!wired && scout_link.candidate);
    device_button(16,218,208,"Forget paired C5",false);
    const bool updating=scout_link.ota_state==LINK_OTA_RECEIVING;
    device_button(16,278,100,updating?"Updating":"Update C5",updating || scout_link.c5_window);device_button(124,278,100,"Sound",false);
    if(updating) {
        snprintf(line,sizeof(line),"Updating C5 %lu%% - keep both on",
                 (unsigned long)(scout_link.ota_total?(uint64_t)scout_link.ota_done*100/scout_link.ota_total:0));
        device_text(18,258,line,CYD_RGB(64,218,190),CYD_FONT_SMALL);
    } else if(scout_link.ota_state==LINK_OTA_DONE)device_text(18,258,"C5 updated, restarting",CYD_RGB(64,218,190),CYD_FONT_SMALL);
    else if(scout_link.ota_state==LINK_OTA_FAILED)device_text(18,258,link_ota_error_text(scout_link.ota_error),CYD_YELLOW,CYD_FONT_SMALL);
    else if(scout_link.c5_window)device_text(18,258,"C5 BOOT window open",CYD_RGB(64,218,190),CYD_FONT_SMALL);
    else if(scout_link.error){snprintf(line,sizeof(line),"Link error: %d",scout_link.error);device_text(18,258,line,CYD_YELLOW,CYD_FONT_SMALL);}
}
static void ui_render(const scout_sweep_t *local,bool remote_live,int64_t now) {
    rectangle(0,0,WIDTH,HEIGHT,BG);
    switch(ui.page) {
    case UI_HOME:render_home(local);break;
    case UI_SPECTRUM:render_spectrum(&shown[0],false);break;
    case UI_CONTROL:render_spectrum(&shown[0],true);break;
    case UI_DUAL:render_dual(remote_live);break;
    case UI_RID:render_remote(now);break;
    case UI_LOG:render_log();break;
    case UI_DETAIL:render_detail();break;
    case UI_LINK:render_link();break;
    case UI_AUDIO:render_audio();break;
    default:render_settings();break;
    }
    if(save_fault && ui.page!=UI_SETTINGS)label(170,12,"SAVE !",AMBER,0);
    if(ui.confirm_forget && ui.page==UI_LINK) {
        scout_round(16,86,208,124,9,CYD_RGB(35,47,64));
        cyd_label(28,103,"Forget paired C5?",CYD_WHITE,CYD_RGB(35,47,64),CYD_FONT_UI);
        cyd_label(28,132,"Both boards must pair again",CYD_GREY,CYD_RGB(35,47,64),CYD_FONT_SMALL);
        device_button(25,164,88,"Cancel",false);device_button(127,164,88,"Forget",true);return;
    }
    if(ui.confirm_transport && ui.page==UI_LINK) {
        const bool wired=scout_link.transport==LINK_WIRED;
        scout_round(16,86,208,124,9,CYD_RGB(35,47,64));
        cyd_label(28,103,wired?"Switch to wireless?":"Switch to wired?",CYD_WHITE,CYD_RGB(35,47,64),CYD_FONT_UI);
        cyd_label(28,132,wired?"Radios will transmit":"Both boards restart",CYD_GREY,CYD_RGB(35,47,64),CYD_FONT_SMALL);
        device_button(25,164,88,"Cancel",false);device_button(127,164,88,"Switch",true);return;
    }
    if(ui.confirm_ota && ui.page==UI_LINK) {
        scout_round(16,86,208,124,9,CYD_RGB(35,47,64));
        cyd_label(28,103,"Update C5 firmware?",CYD_WHITE,CYD_RGB(35,47,64),CYD_FONT_UI);
        cyd_label(28,132,"Keep both boards powered",CYD_GREY,CYD_RGB(35,47,64),CYD_FONT_SMALL);
        device_button(25,164,88,"Cancel",false);device_button(127,164,88,"Update",true);return;
    }
    if(ui.confirm_clear || ui.confirm_forget) {
        box(16,86,208,124,rgb(35,47,64));centered(120,103,ui.confirm_forget?"Forget paired C5?":"Clear signal history?",INK,1);
        centered(120,132,ui.confirm_forget?"Both boards must pair again":"This removes saved entries",MUTED,0);
        button(25,164,88,"CANCEL",false);button(127,164,88,"CLEAR",true);
    }
}
