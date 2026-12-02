/* Test the real sweep/window/FFT-bin pipeline against synthetic IQ.
 * The host DFT replaces the ESP DSP kernel only; no hardware is needed. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "../espsoup/main/scout_dual/scan.c"
static int64_t clock_us;
static unsigned calls, tone_khz;
static bool fail;
int64_t esp_timer_get_time(void) { return clock_us+=1000; }
int dsps_fft2r_init_fc32(float *table, int size) { (void)table; assert(size==256); return 0; }
int dsps_fft2r_fc32(float *data, int size) {
    float out[512];
    for(int k=0;k<size;k++) {
        float re=0, im=0;
        for(int n=0;n<size;n++) {
            double phase=2*M_PI*k*n/size;
            re+=data[2*n]*cos(phase)+data[2*n+1]*sin(phase);
            im+=data[2*n+1]*cos(phase)-data[2*n]*sin(phase);
        }
        out[2*k]=re; out[2*k+1]=im;
    }
    memcpy(data,out,sizeof(out)); return 0;
}
int dsps_bit_rev_fc32(float *data, int size) { (void)data; (void)size; return 0; }
bool scout_radio_capture(unsigned mhz, const uint32_t **words) {
    static uint32_t iq[256]; calls++;
    if(fail) return false;
    int offset=(int)tone_khz-(int)mhz*1000;
    for(unsigned n=0;n<256;n++) {
        double phase=2*M_PI*offset*n/40000;
        int i=0,q=0;
        if(abs(offset)<19000) { i=lrint(128*cos(phase)); q=lrint(128*sin(phase)); }
        iq[n]=((unsigned)i&1023)|(((unsigned)q&1023)<<10);
    }
    *words=iq; return true;
}
static void sweep(unsigned low,unsigned high,unsigned rf,unsigned steps) {
    scout_sweep_t s; tone_khz=rf; calls=0;
    scout_scan_init(&s,low,high);
    for(unsigned i=0;i<steps-1;i++) assert(!scout_scan_step(&s));
    assert(scout_scan_step(&s)); assert(calls==steps && s.sequence==1 && s.errors==0);
    for(unsigned i=0;i<SCOUT_BINS;i++) assert(s.level[i]!=SCOUT_MISSING);
    int peak=scout_peak(&s); assert(peak>=0);
    unsigned frequency=scout_bin_mhz(&s,peak);
    assert(abs((int)frequency-(int)(rf/1000))<=(low==2400?2:5));
    /* Complex amplitude 0.25 FS: -15.05 dBFS with the declared sqrt(2) reference. */
    assert(s.level[peak]>=-18 && s.level[peak]<=-14);
    fail=true;
    for(unsigned i=0;i<steps;i++) (void)scout_scan_step(&s);
    assert(s.sequence==2 && s.errors==steps && scout_peak(&s)==-1);
    fail=false;
}
int main(void) {
    sweep(2400,2484,2453000,4);
    sweep(5362,5945,5843000,30);
    sweep(5362,5945,5365000,30);
    sweep(5362,5945,5943000,30);
    puts("S3 and C5 real scan pipeline: tone frequency/amplitude, all bins, band edges and capture failures passed");
}
