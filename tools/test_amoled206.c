/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#define CONFIG_SCOUT_BOARD_AMOLED206 1
#include "../espsoup/main/scout_dual/viewport.h"
#include "../espsoup/main/scout_dual/voice_policy.h"
int main(void) {
    int x,y;
    for(int landscape=0;landscape<2;landscape++) {
        for(int py=0;py<PANEL_H;py++)for(int px=0;px<PANEL_W;px++) {
            bool in=scout_viewport(landscape,px,py,&x,&y);
            assert(in==(landscape?px>=STATUS_HEIGHT:py>=STATUS_HEIGHT));
            if(in){assert(x>=0 && x<(landscape?320:240));assert(y>=0 && y<(landscape?240:320));}
        }
    }
    assert(!scout_viewport(false,-1,100,&x,&y));
    assert(!scout_viewport(false,410,100,&x,&y));
    assert(!scout_viewport(false,100,502,&x,&y));
    voice_policy_t p={0};
    assert(voice_policy_step(&p,100,0,false,false,false,false,false,false,false)==VOICE_COUNT);
    assert(voice_policy_step(&p,200,3200,true,false,false,true,true,true,true)==VOICE_CRITICAL);
    assert(voice_policy_step(&p,300,3200,true,false,false,false,false,false,false)==VOICE_COUNT);
    assert(voice_policy_step(&p,30000300,3200,true,false,false,false,false,false,false)==VOICE_CRITICAL);
    p=(voice_policy_t){0};
    assert(voice_policy_step(&p,100,3300,true,false,false,false,false,false,false)==VOICE_LOW);
    assert(voice_policy_step(&p,200,3300,true,false,false,false,false,false,false)==VOICE_COUNT);
    p=(voice_policy_t){0};
    assert(voice_policy_step(&p,100,4000,true,true,false,false,false,false,false)==VOICE_COUNT);
    assert(voice_policy_step(&p,200,4000,true,true,true,false,false,false,false)==VOICE_COUNT);
    assert(voice_policy_step(&p,300,4000,true,true,false,false,false,false,false)==VOICE_COUNT);
    assert(voice_policy_step(&p,3000299,4000,true,true,false,false,false,false,false)==VOICE_COUNT);
    assert(voice_policy_step(&p,3000300,4000,true,true,false,false,false,false,false)==VOICE_LINK);
    assert(voice_policy_step(&p,4000000,4000,true,false,false,false,false,false,false)==VOICE_COUNT);
    p=(voice_policy_t){0};
    assert(voice_policy_step(&p,100,0,false,false,false,true,false,false,false)==VOICE_ANALOG);
    assert(voice_policy_step(&p,200,0,false,false,false,true,false,false,false)==VOICE_COUNT);
    assert(voice_policy_step(&p,60000200,0,false,false,false,true,false,false,false)==VOICE_ANALOG);
    puts("PASS: AMOLED viewport bounds, invalid battery, warning priority/cooldowns, link-loss grace and no initial-link alarm");
}
