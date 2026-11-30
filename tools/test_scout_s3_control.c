/* Synthetic classifier fixtures adapted from tests/scout/test_digital.c. */
#include "../espsoup/main/scout_dual/control_decode.h"
#include "../espsoup/main/scout_dual/control_ddc.h"
#include "../espsoup/main/scout_dual/main_rf_decode.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
static uint32_t samples[16380],rng=1873;
static int16_t sine[1024];
static uint32_t noise(void) {rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng&0xfffff;}
static void symbols(unsigned lag,unsigned period) {
    for(unsigned i=0;i<16380;i++)samples[i]=noise();
    for(unsigned at=37;at+period<=16380;at+=period)
        for(unsigned i=0;i<period-lag;i++)samples[at+i]=samples[at+i+lag];
}
int main(void) {
    int16_t bins[256];scout_rf_shape_t shape;
    for(unsigned i=0;i<256;i++)bins[i]=-9000;
    scout_rf_shape(bins,&shape);assert(!shape.width_khz);
    for(unsigned i=64;i<128;i++)bins[i]=-6000;
    scout_rf_shape(bins,&shape);assert(shape.width_khz>=9000 && shape.contrast==3000 && shape.offset_khz<0);
    bins[128]=0;scout_rf_shape(bins,&shape);assert(shape.width_khz>=9000);
    scout_rf_shape(NULL,&shape);assert(!shape.width_khz);
    symbols(3657,4114);scout_rf_quality_t quality;
    assert(scout_rf_timing(samples,16380,2,&quality)==2 && quality.coherence>=68);
    assert(scout_rf_timing(samples,16380,2,NULL)==2);
    assert(!scout_rf_timing(samples,16380,0,&quality));
    assert(!scout_rf_timing(NULL,16380,7,&quality));
    control_quality_t q;
    for(unsigned i=0;i<1024;i++)sine[i]=(int16_t)lround(16383*sin(i*6.283185307179586/1024));
    for(unsigned i=0;i<16380;i++)samples[i]=noise();
    assert(!control_timing(samples,16380,&q));
    symbols(1333,1427);assert(control_timing(samples,16380,&q)==1 && q.coherence>=68);
    symbols(2667,2854);assert(control_timing(samples,16380,&q)==4 && q.coherence>=68);
    for(unsigned i=0;i<16380;i++)samples[i]=123;
    assert(!control_timing(samples,16380,&q));assert(!control_timing(samples,4000,&q));
    for(unsigned sf=5;sf<=8;sf++) {
        double period=(1u<<sf)*2000000.0/812500.0;
        for(unsigned i=0;i<1280;i++) {
            double t=fmod(i+28,period),phase=6.283185307179586*(0.203125*(t*t/period-t)+0.025*i);
            int16_t I=(int16_t)lround(14000*cos(phase)+(int)(noise()%801)-400);
            int16_t Q=(int16_t)lround(14000*sin(phase)+(int)(noise()%801)-400);
            samples[i]=(uint16_t)I|((uint32_t)(uint16_t)Q<<16);
        }
        assert(control_chirps(samples,1280,sine,&q)==sf && q.coherence>=76);
    }
    for(unsigned i=0;i<1280;i++)samples[i]=(uint16_t)(int16_t)lround(15000*cos(0.32*i))|
        ((uint32_t)(uint16_t)(int16_t)lround(15000*sin(0.32*i))<<16);
    assert(!control_chirps(samples,1280,sine,&q));
    /* Exercise the actual S3 16 MS/s mixing/filter/decimation path too. */
    for(unsigned sf=5;sf<=8;sf++) {
        double period=(1u<<sf)*2000000.0/812500.0;
        for(unsigned i=0;i<12929;i++) {
            double t=fmod(i/8.0+28,period);
            double phase=6.283185307179586*(0.203125*(t*t/period-t)+0.025*i);
            int I=(int)lround(220*cos(phase)),Q=(int)lround(220*sin(phase));
            samples[i]=((unsigned)I&1023)|(((unsigned)Q&1023)<<10);
        }
        const uint32_t *ddc=control_ddc(samples,1600);
        assert(control_chirps(ddc,1600,control_sine,&q)==sf);
    }
    for(unsigned i=0;i<1280;i++)samples[i]=noise()<<6;
    assert(!control_chirps(samples,1280,sine,&q));
    puts("S3 control port: SF5-SF8 LoRa chirps, both OFDM timings, constant carrier and noise rejection passed");
}
