/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "wire.h"
#include <stdlib.h>

enum { UI_HOME, UI_SPECTRUM, UI_DUAL, UI_CONTROL, UI_RID, UI_LOG, UI_SETTINGS, UI_DETAIL, UI_LINK, UI_ANALOG, UI_DIGITAL, UI_COMPOSITE, UI_CALIBRATION, UI_AUDIO, UI_PAGE_COUNT };
enum {UI_CLEAR_PLOT=UI_PAGE_COUNT,UI_PAIR_MODE,UI_PAIR_CONFIRM,UI_PAIR_WINDOW,UI_PAIR_FORGET,UI_AUDIO_TOGGLE,UI_AUDIO_LOW,UI_AUDIO_HIGH,UI_AUDIO_PREV,UI_AUDIO_NEXT,UI_OTA_START,UI_TRANSPORT_TOGGLE};
enum { UI_RF, UI_ELRS, UI_DJI, UI_RID_WIFI, UI_RID_BLE };
#define UI_LOG_SIZE 24
typedef struct { uint8_t startup, view, peaks, threshold; } ui_preferences_t;
typedef struct {
    uint32_t first_boot, first_s, last_boot, last_s, hits;
    uint16_t mhz;
    int8_t level;
    uint8_t kind;
    char id[21];
} ui_entry_t;
typedef struct { uint32_t version, boot, count; ui_entry_t entry[UI_LOG_SIZE]; } ui_log_t;
typedef struct {
    unsigned page, log_page, selection;
    bool held, confirm_clear,confirm_forget,confirm_ota,confirm_transport,preferences_dirty, log_dirty;
    ui_preferences_t preferences;
    ui_log_t log;
    unsigned candidate_mhz, candidate_hits;
    int64_t observation_at;
} ui_state_t;

static inline bool ui_preferences_valid(const ui_preferences_t *p) {
    return p->startup<=UI_RID && p->view<=2 && p->peaks<=1 && p->threshold>=6 && p->threshold<=30;
}
static inline bool ui_log_valid(const ui_log_t *log) {
    if(log->version!=1 || !log->boot || log->count>UI_LOG_SIZE) return false;
    for(unsigned i=0;i<log->count;i++) {
        const ui_entry_t *e=&log->entry[i];
        if(e->kind>UI_RID_BLE || e->id[20] || e->level>0 || !e->first_boot || !e->last_boot) return false;
        if(e->mhz && (e->mhz<2400 || e->mhz>6000)) return false;
        for(unsigned j=0;j<20 && e->id[j];j++) if(e->id[j]<32 || e->id[j]>126) return false;
    }
    return true;
}
static inline void ui_init(ui_state_t *u) {
    memset(u,0,sizeof(*u));
    u->preferences=(ui_preferences_t){UI_HOME,2,1,12};
    u->log=(ui_log_t){.version=1,.boot=1};
}
static inline int ui_floor(const scout_sweep_t *s) {
    int8_t sorted[SCOUT_BINS]; unsigned count=0;
    for(unsigned i=0;i<SCOUT_BINS;i++) if(s->level[i]!=SCOUT_MISSING) {
        int value=s->level[i]; unsigned j=count++;
        while(j && sorted[j-1]>value) {sorted[j]=sorted[j-1];j--;}
        sorted[j]=value;
    }
    return count>=SCOUT_BINS/2?sorted[count/2]:SCOUT_MISSING;
}
static inline void ui_record(ui_state_t *u,unsigned kind,unsigned mhz,int level,const char *id,int64_t now) {
    unsigned at=u->log.count;
    for(unsigned i=0;i<u->log.count;i++) {
        ui_entry_t *e=&u->log.entry[i];
        if(e->kind==kind && ((id && id[0]) ? !strncmp(e->id,id,20) : abs((int)e->mhz-(int)mhz)<=3)) {at=i;break;}
    }
    ui_entry_t e={.first_boot=u->log.boot,.first_s=(uint32_t)(now/1000000),.level=(int8_t)level};
    bool existing=at<u->log.count;
    if(existing) e=u->log.entry[at];
    else if(u->log.count<UI_LOG_SIZE) u->log.count++;
    if(at>=UI_LOG_SIZE) at=UI_LOG_SIZE-1;
    e.last_boot=u->log.boot; e.last_s=(uint32_t)(now/1000000); e.hits++;
    /* Keep RF grouping anchored so successive nearby peaks cannot merge a whole band. */
    if(!existing || kind>=UI_RID_WIFI)e.mhz=(uint16_t)mhz;
    e.level=(int8_t)level; e.kind=(uint8_t)kind;
    if(id) {strncpy(e.id,id,20);e.id[20]=0;}
    if(at) memmove(u->log.entry+1,u->log.entry,at*sizeof(e));
    u->log.entry[0]=e;u->log_dirty=true;
}
static inline void ui_observe(ui_state_t *u,const scout_sweep_t *s,int64_t now) {
    if(now-u->observation_at<200000) return;
    u->observation_at=now;
    int peak=scout_peak(s),floor=ui_floor(s);
    if(peak<0 || floor==SCOUT_MISSING || s->level[peak]-floor<u->preferences.threshold) {u->candidate_hits=0;return;}
    unsigned mhz=scout_bin_mhz(s,(unsigned)peak);
    if(abs((int)mhz-(int)u->candidate_mhz)>3) u->candidate_hits=0;
    u->candidate_mhz=mhz;
    if(u->candidate_hits<3) u->candidate_hits++;
    if(u->candidate_hits>=3) ui_record(u,UI_RF,mhz,s->level[peak],NULL,now);
}
/* All touch hitboxes are shared by the renderer and host tests. */
static inline unsigned ui_tap(ui_state_t *u,int x,int y) {
    unsigned before=u->page;
    if(x<8 || x>=232 || y<8 || y>=315) return before;
    if(u->confirm_forget) {
        if(y>=164 && y<196 && ((x>=25 && x<113) || (x>=127 && x<215))) {
            u->confirm_forget=false;if(x>=127)return UI_PAIR_FORGET;
        }
        return before;
    }
    if(u->confirm_transport) {
        if(y>=164 && y<196 && ((x>=25 && x<113) || (x>=127 && x<215))) {
            u->confirm_transport=false;if(x>=127)return UI_TRANSPORT_TOGGLE;
        }
        return before;
    }
    if(u->confirm_ota) {
        if(y>=164 && y<196 && ((x>=25 && x<113) || (x>=127 && x<215))) {
            u->confirm_ota=false;if(x>=127)return UI_OTA_START;
        }
        return before;
    }
    if(u->confirm_clear) {
        if(y>=164 && y<196 && ((x>=25 && x<113) || (x>=127 && x<215))) {
            if(x>=127) {u->log.count=0;u->log_dirty=true;u->log_page=0;}
            u->confirm_clear=false;
        }
        return before;
    }
    if(u->page!=UI_HOME && x<66 && y<46) {u->page=u->page==UI_DETAIL?UI_LOG:u->page==UI_AUDIO?UI_LINK:UI_HOME;return before;}
    if(u->page==UI_HOME) {
        if(x>=16 && x<224 && y>=55 && y<263 && (y-55)%52<46) {
            static const unsigned pages[]={UI_ANALOG,UI_DIGITAL,UI_CONTROL,UI_RID};u->page=pages[(y-55)/52];
        } else if(x>=16 && x<224 && y>=264 && y<316 && (y-264)%28<24) {
            static const unsigned tools[2][2]={{UI_SPECTRUM,UI_SETTINGS},{UI_LOG,UI_COMPOSITE}};
            if(x<114 || x>=126)u->page=tools[(y-264)/28][x>=126];
        }
    } else if((u->page==UI_SPECTRUM || u->page==UI_CONTROL || u->page==UI_DUAL) && y>=242) {
        if(x<80) u->held=!u->held;
        else if(x<158) {u->preferences.view=(u->preferences.view+1)%3;u->preferences_dirty=true;}
        else return UI_CLEAR_PLOT;
    } else if(u->page==UI_LINK) {
        if(y>=278){if(x<120)u->confirm_ota=true;else u->page=UI_AUDIO;return before;}
        if(y>=64 && y<108){if(x<120){u->confirm_transport=true;return before;}return UI_PAIR_MODE;}
        if(y>=174 && y<210)return UI_PAIR_CONFIRM;
        if(y>=218 && y<254)u->confirm_forget=true;
    } else if(u->page==UI_AUDIO) {
        if(y>=64 && y<108)return UI_AUDIO_TOGGLE;
        if(y>=116 && y<166)return x<80?UI_AUDIO_PREV:UI_AUDIO_NEXT;
        if(y>=184 && y<216)return UI_AUDIO_LOW;
        if(y>=226 && y<258)return UI_AUDIO_HIGH;
    } else if(u->page==UI_SETTINGS && y>=242) {
        u->page=y>=278?UI_AUDIO:UI_LINK;
    } else if(u->page==UI_SETTINGS && y>=56 && y<236) {
        unsigned row=(unsigned)(y-56)/36;
        if(row==0) u->preferences.startup=(u->preferences.startup+1)%(UI_RID+1);
        if(row==1) u->preferences.view=(u->preferences.view+1)%3;
        if(row==2) u->preferences.peaks=!u->preferences.peaks;
        if(row==3) u->preferences.threshold=u->preferences.threshold>=30?6:u->preferences.threshold+6;
        if(row==4) u->confirm_clear=true;
        else u->preferences_dirty=true;
    } else if(u->page==UI_LOG) {
        if(y>=55 && y<231) {
            unsigned at=u->log_page*4+(unsigned)(y-55)/44;
            if(at<u->log.count) {u->selection=at;u->page=UI_DETAIL;}
        } else if(y>=242) {
            if(x<80 && u->log_page) u->log_page--;
            else if(x>=80 && x<158 && (u->log_page+1)*4<u->log.count) u->log_page++;
            else if(x>=158) u->confirm_clear=true;
        }
    }
    return before;
}
