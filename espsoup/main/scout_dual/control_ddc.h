/* SPDX-License-Identifier: GPL-3.0-or-later
 * Bounded S3 16 MS/s -> 2 MS/s DDC. Overwrites the completed CPU-owned dump.
 * NCO, FIR and in-place decimation follow c5_dsp.h with the S3's native rate. */
#pragma once
#include "control_decode.h"
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static int16_t control_sine[1024];
static float control_fir[129];
static bool control_tables_ready;
static const uint32_t *control_ddc(const uint32_t *raw,unsigned out_n) {
    if(!control_tables_ready) {
        for(unsigned i=0;i<1024;i++)control_sine[i]=(int16_t)lrintf(16384*sinf(2*M_PI*i/1024));
        float sum=0;
        for(int i=0;i<129;i++) {int x=i-64;control_fir[i]=(x?sinf(M_PI*x/8)/(M_PI*x):0.125f)*(0.5f-0.5f*cosf(2*M_PI*i/128));sum+=control_fir[i];}
        for(unsigned i=0;i<129;i++)control_fir[i]/=sum;
        control_tables_ready=true;
    }
    unsigned n=out_n*8+129;int64_t mi=0,mq=0;
    for(unsigned i=0;i<n;i++){mi+=control_i(raw[i]);mq+=control_q(raw[i]);}
    int I0=(int)(mi*64/n),Q0=(int)(mq*64/n);uint32_t phase=0;
    uint32_t *w=(uint32_t *)raw;int16_t *packed=(int16_t *)w;
    for(unsigned i=0;i<n;i++) {
        int I=control_i(w[i])*64-I0,Q=control_q(w[i])*64-Q0;
        int C=control_sine[((phase>>22)+256)&1023],S=control_sine[phase>>22];phase+=107374182u;
        int a=(I*C+Q*S)>>14,b=(Q*C-I*S)>>14;
        if(a>32767)a=32767;
        if(a<-32768)a=-32768;
        if(b>32767)b=32767;
        if(b<-32768)b=-32768;
        w[i]=(uint16_t)a|((uint32_t)(uint16_t)b<<16);
    }
    for(unsigned i=0;i<out_n;i++) {
        float a=0,b=0;
        for(unsigned t=0;t<129;t++){a+=packed[2*(i*8+t)]*control_fir[t];b+=packed[2*(i*8+t)+1]*control_fir[t];}
        w[i]=(uint16_t)(int16_t)lrintf(a)|((uint32_t)(uint16_t)(int16_t)lrintf(b)<<16);
    }
    return w;
}
