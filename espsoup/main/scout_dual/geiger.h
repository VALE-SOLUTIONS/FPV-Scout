/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define GEIGER_LOW_HZ 1200u
#define GEIGER_HIGH_HZ 3200u
enum {GEIGER_CLASSIC,GEIGER_CRICKET,GEIGER_SCRITCH,GEIGER_WARBLE,GEIGER_TICKING,GEIGER_PACK_COUNT};
static const char *const geiger_pack_names[]={"Classic","Cricket","Scritch","Warble","Ticking"};
static const char *const geiger_pack_descriptions[]={"Short Geiger clicks","Three quick chirps","Raspy frequency chatter","Rising and falling notes","Short, dry ticks"};
static inline unsigned geiger_duration(unsigned pack) {
    static const unsigned durations[]={6000,28000,20000,40000,2000};
    return durations[pack<GEIGER_PACK_COUNT?pack:GEIGER_CLASSIC];
}
/* Synthesized buzzer voices; every high-band voice stays above every low one. */
static inline unsigned geiger_voice(unsigned pack,unsigned band,unsigned age) {
    if(age>=geiger_duration(pack))return 0;
    unsigned base=band?GEIGER_HIGH_HZ:GEIGER_LOW_HZ;
    switch(pack) {
    case GEIGER_CRICKET:
        if(age%10000>=6000)return 0;
        return base+400-(age%10000)*400/6000;
    case GEIGER_SCRITCH: {
        unsigned hash=(age/2000+1)*2654435761u;hash^=hash>>13;
        return base-400+hash%801;
    }
    case GEIGER_WARBLE: {
        unsigned phase=(age/2000)%8,triangle=phase<4?phase:7-phase;
        return base-300+triangle*200;
    }
    case GEIGER_TICKING:return base+200;
    default:return base;
    }
}
typedef struct {
    int64_t seen[2],next[2],off_at,test_until,on_at;
    unsigned strength[2],test_band,last_band,pack;
    bool enabled,on;
} geiger_clock_t;
static inline unsigned geiger_rate(unsigned contrast) {
    if(contrast<6)return 0;
    unsigned rate=1+(contrast-6)*29/30;return rate>30?30:rate;
}
static inline unsigned geiger_step(geiger_clock_t *g,int64_t now) {
    bool testing=now<g->test_until;
    if(!g->enabled && !testing){g->on=false;return 0;}
    if(g->on && now<g->off_at)return geiger_voice(g->pack,g->last_band,(unsigned)(now-g->on_at));
    g->on=false;bool due[2]={false,false};unsigned rates[2];
    for(unsigned i=0;i<2;i++) {
        rates[i]=testing?(i==g->test_band?8:0):g->enabled && now-g->seen[i]<2000000 && g->seen[i]>0?geiger_rate(g->strength[i]):0;
        due[i]=rates[i] && now>=g->next[i];
    }
    if(!due[0] && !due[1])return 0;
    unsigned band=due[0] && due[1]?!g->last_band:due[1]?1:0;
    g->last_band=band;g->next[band]=now+1000000/rates[band];g->on_at=now;g->off_at=now+geiger_duration(g->pack);g->on=true;
    return geiger_voice(g->pack,band,0);
}
extern bool scout_audio_enabled;
extern unsigned scout_audio_pack;
extern int scout_audio_error;
void scout_audio_init(void);
void scout_audio_observe(unsigned band,unsigned contrast,int64_t now);
void scout_audio_enable(bool enabled);
void scout_audio_test(unsigned band);
void scout_audio_set_pack(unsigned pack);
