/* SPDX-License-Identifier: GPL-3.0-or-later
 * C port of rust-scout/src/digital.rs timing/chirp classifiers.
 * Experimental waveform matches, not protocol decoding or LQ. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
typedef struct {uint32_t power,coherence;} control_quality_t;
static inline int control_i(uint32_t w) {return (int32_t)(w<<22)>>22;}
static inline int control_q(uint32_t w) {return (int32_t)(w<<12)>>22;}
static inline uint32_t control_magnitude(int64_t i,int64_t q) {
    uint64_t a=(uint64_t)llabs(i),b=(uint64_t)llabs(q);
    return (uint32_t)(a>b?a+3*b/8:b+3*a/8);
}
static inline unsigned control_coherence(const uint32_t *s,unsigned at,unsigned lag,unsigned length) {
    int64_t real=0,imag=0;uint64_t energy=0;
    for(unsigned k=at;k<at+length;k+=4) {
        int a=(control_i(s[k])-control_i(s[k-1]))/2,b=(control_q(s[k])-control_q(s[k-1]))/2;
        int c=(control_i(s[k+lag])-control_i(s[k+lag-1]))/2,d=(control_q(s[k+lag])-control_q(s[k+lag-1]))/2;
        real+=a*c+b*d;imag+=b*c-a*d;energy+=(unsigned)(a*a+b*b+c*c+d*d);
    }
    if(!energy) return 0;
    unsigned result=(unsigned)((uint64_t)control_magnitude(real,imag)*20/(energy/10?energy/10:1));
    return result>100?100:result;
}
static inline unsigned control_timing_match(const uint32_t *s,unsigned n,unsigned lag,unsigned period,unsigned prefix) {
    unsigned length=3*prefix/4,needed=2*period+lag+length;
    if(n<=needed) return 0;
    unsigned limit=n-needed;if(limit>2*period)limit=2*period;
    for(unsigned start=1;start<limit;start+=prefix/5) {
        unsigned quality=100;bool matched=true;
        for(unsigned symbol=0;symbol<3;symbol++) {
            unsigned at=start+symbol*period,after=at+period/2;
            unsigned guard=after+lag+length<=n?after:at-period/2;
            unsigned on=control_coherence(s,at,lag,length);
            if(on<68 || on<30+control_coherence(s,guard,lag,length)) {matched=false;break;}
            if(on<quality)quality=on;
        }
        if(matched)return quality;
    }
    return 0;
}
static inline unsigned control_timing(const uint32_t *s,unsigned n,control_quality_t *q) {
    *q=(control_quality_t){0};if(!s || n<4096 || n>16380)return 0;
    unsigned a=control_timing_match(s,n,1333,1427,94),b=control_timing_match(s,n,2667,2854,188);
    if(!a && !b)return 0;
    uint64_t power=0;unsigned count=0;
    for(unsigned i=0;i<n;i+=32) {int I=control_i(s[i]),Q=control_q(s[i]);power+=(unsigned)(I*I+Q*Q);count++;}
    *q=(control_quality_t){(uint32_t)(power/count),a>b?a:b};return a?1:4;
}
static inline bool control_chirp_score(const uint32_t *s,unsigned start,unsigned length,uint32_t advance,
                                       const int16_t *sine,control_quality_t *out) {
    int64_t ri=0,rq=0,ci=0,cq=0,si=0,sq=0;uint32_t power=0,phase=0;
    for(unsigned n=start;n<start+length;n+=2) {
        int a=(int16_t)s[n]>>6,b=(int16_t)(s[n]>>16)>>6;
        int c=(int16_t)s[n+8]>>6,d=(int16_t)(s[n+8]>>16)>>6;
        int real=(a*c+b*d)>>6,imag=(a*d-b*c)>>6;
        unsigned theta=phase>>22;int C=sine[(theta+256)&1023],S=sine[theta];
        ri+=(real*C+imag*S)>>14;rq+=(imag*C-real*S)>>14;
        ci+=(real*C-imag*S)>>14;cq+=(imag*C+real*S)>>14;
        si+=real;sq+=imag;power+=(unsigned)((a*a+b*b+c*c+d*d)>>7);phase+=advance;
    }
    if(power<length*6)return false;
    uint32_t first=control_magnitude(ri,rq),second=control_magnitude(ci,cq);
    uint32_t chirp=first>second?first:second,carrier=control_magnitude(si,sq);
    if((uint64_t)chirp*100<(uint64_t)power*76 || (uint64_t)chirp*100<(uint64_t)carrier*100+(uint64_t)power*36)return false;
    unsigned quality=(unsigned)((uint64_t)chirp*100/power);
    *out=(control_quality_t){power*64/((length+1)/2),quality>100?100:quality};return true;
}
static inline unsigned control_chirps(const uint32_t *s,unsigned n,const int16_t *sine,control_quality_t *q) {
    *q=(control_quality_t){0};if(!s || !sine || n<100 || n>1600)return 0;
    static const unsigned periods[]={79,158,315,630};
    static const uint32_t advances[]={354418688,177209344,88604672,44302336};
    for(unsigned sf=0;sf<4;sf++) {
        unsigned period=periods[sf],length=period/2;if(n<period+length+8)continue;
        for(unsigned at=0;at<n-period-length-8+1;at+=period/5) {
            control_quality_t first,second;
            if(control_chirp_score(s,at,length,advances[sf],sine,&first) &&
               control_chirp_score(s,at+period,length,advances[sf],sine,&second)) {
                *q=(control_quality_t){(first.power+second.power)/2,first.coherence<second.coherence?first.coherence:second.coherence};
                return sf+5;
            }
        }
    }
    return 0;
}
