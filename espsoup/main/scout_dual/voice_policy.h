/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum {VOICE_TEST,VOICE_LOW,VOICE_CRITICAL,VOICE_LINK,VOICE_ANALOG,VOICE_DIGITAL,VOICE_CONTROL,VOICE_REMOTE,VOICE_COUNT};
typedef struct {
    bool seen_online;
    int64_t lost_at,next[VOICE_COUNT];
} voice_policy_t;
/* A warning is telemetry, never a claim about threat, bearing or range. */
static inline unsigned voice_policy_step(voice_policy_t *p,int64_t now,int mv,bool valid,
    bool paired,bool online,bool analog,bool digital,bool control,bool remote) {
    if(online){p->seen_online=true;p->lost_at=0;}
    else if(paired && p->seen_online && !p->lost_at)p->lost_at=now;
    if(!paired){p->lost_at=0;p->seen_online=false;}
    bool active[VOICE_COUNT]={false,valid && mv<=3400,valid && mv<=3250,
        paired && p->lost_at && now-p->lost_at>=3000000,analog,digital,control,remote};
    const unsigned priority[]={VOICE_CRITICAL,VOICE_LOW,VOICE_LINK,VOICE_ANALOG,VOICE_CONTROL,VOICE_DIGITAL,VOICE_REMOTE};
    for(unsigned i=0;i<sizeof(priority)/sizeof(priority[0]);i++) {
        unsigned id=priority[i];
        if(id==VOICE_LOW && active[VOICE_CRITICAL])continue;
        if(active[id] && now>=p->next[id]){p->next[id]=now+(id==VOICE_CRITICAL?30000000:60000000);return id;}
    }
    return VOICE_COUNT;
}
