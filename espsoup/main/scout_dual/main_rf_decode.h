/* SPDX-License-Identifier: GPL-3.0-or-later
 * C ABI port of rust-scout/src/digital.rs for the Xtensa main UI. */
#pragma once
#include "control_decode.h"
#include "../families/c5_c6_c61/scout_digital.h"
#include <string.h>
#include <limits.h>
void scout_rf_shape(const int16_t *bins,scout_rf_shape_t *out) {
    *out=(scout_rf_shape_t){0};if(!bins)return;
    int16_t levels[48],sorted[48];
    for(unsigned g=0;g<48;g++) {
        int16_t group[4];memcpy(group,bins+32+g*4,sizeof(group));
        for(unsigned i=1;i<4;i++)for(unsigned j=i;j && group[j]<group[j-1];j--){int16_t t=group[j];group[j]=group[j-1];group[j-1]=t;}
        levels[g]=group[1];
    }
    levels[23]=levels[24]=levels[22]<levels[25]?levels[22]:levels[25];memcpy(sorted,levels,sizeof(sorted));
    for(unsigned i=1;i<48;i++)for(unsigned j=i;j && sorted[j]<sorted[j-1];j--){int16_t t=sorted[j];sorted[j]=sorted[j-1];sorted[j-1]=t;}
    int floor=sorted[12];unsigned start=0;
    while(start<48) {
        if(levels[start]<floor+1000){start++;continue;}
        unsigned end=start+1;while(end<48 && levels[end]>=floor+1000)end++;
        unsigned width=end-start;
        if(width>=8){unsigned contrast=0;for(unsigned i=start;i<end;i++)contrast+=levels[i]-floor;contrast/=width;
            if(contrast>out->contrast)*out=(scout_rf_shape_t){((int)(start+end)-48)*625/2,width*625,contrast};}
        start=end;
    }
}
uint32_t scout_rf_timing(const uint32_t *words,size_t count,uint32_t profiles,scout_rf_quality_t *quality) {
    if(quality)*quality=(scout_rf_quality_t){0};
    if(!words || count<4096 || count>16380)return 0;
    const unsigned flags[]={1,2,4},lags[]={1333,3657,2667},periods[]={1427,4114,2854},prefixes[]={94,457,188};
    unsigned found=0,best=0;
    for(unsigned i=0;i<3;i++)if(profiles&flags[i]){unsigned score=control_timing_match(words,count,lags[i],periods[i],prefixes[i]);if(score){found|=flags[i];if(score>best)best=score;}}
    if(quality && found){uint64_t sum=0;for(unsigned i=0;i<count;i+=32){int I=control_i(words[i]),Q=control_q(words[i]);sum+=(unsigned)(I*I+Q*Q);}*quality=(scout_rf_quality_t){sum/((count+31)/32),best};}
    return found;
}
unsigned scout_elrs_chirps(const uint32_t *words,size_t count,const int16_t *sine,scout_rf_quality_t *quality) {
    control_quality_t q;unsigned result=control_chirps(words,count,sine,&q);
    if(quality)*quality=(scout_rf_quality_t){q.power,q.coherence};
    return result;
}
