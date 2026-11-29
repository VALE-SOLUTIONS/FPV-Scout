/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "ui_state.h"
#include "features.h"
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
static const char *const ui_page_names[]={"Home","Spectrum","Dual band","Control links","Remote ID","Signal log","Settings","Signal detail"};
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
    label(16,12,"FPV SCOUT",INK,2);label(17,39,"S3  /  2.4 GHz receiver",TEAL,0);
    char line[48];int peak=scout_peak(local);
    if(peak>=0)snprintf(line,sizeof(line),"Peak %u MHz   %d dBFS",scout_bin_mhz(local,(unsigned)peak),local->level[peak]);
    else snprintf(line,sizeof(line),"Starting RF capture...");
    label(17,65,line,MUTED,0);
    static const char *const titles[3][2]={{"SPECTRUM","CONTROL"},{"REMOTE ID","DUAL BAND"},{"SIGNAL LOG","SETTINGS"}};
    for(unsigned row=0;row<3;row++)for(unsigned col=0;col<2;col++) {
        int x=12+112*col,y=92+48*row;box(x,y,104,42,PANEL);
        rectangle(x+9,y+10,3,22,col?AMBER:TEAL);centered(x+58,y+14,titles[row][col],INK,0);
    }
    snprintf(line,sizeof(line),"%lu sweeps / %lu logged",(unsigned long)local->sequence,(unsigned long)ui.log.count);
    label(18,248,line,MUTED,0);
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
    label(17,245,"RF levels are relative dBFS",MUTED,0);
    label(17,261,"Pattern alerts are experimental",MUTED,0);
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
    default:render_settings();break;
    }
    if(save_fault && ui.page!=UI_SETTINGS)label(170,12,"SAVE !",AMBER,0);
    if(ui.confirm_clear) {
        box(16,86,208,124,rgb(35,47,64));centered(120,103,"Clear signal history?",INK,1);
        centered(120,132,"This removes saved entries",MUTED,0);
        button(25,164,88,"CANCEL",false);button(127,164,88,"CLEAR",true);
    }
}
