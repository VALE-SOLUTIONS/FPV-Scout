#pragma once
#include <stdint.h>
/* C61: sensor-firmware/main/iq/modem.c noise-floor calibration, CBW20.
 * Approximate two-sided usable bandwidth, not a precision -3 dB specification.
 * S31 retains its separately characterized 21 MHz anchor. */
#define RX_BANDWIDTH_MIN 11u
#define RX_BANDWIDTH_MAX 48u
/* C5 mode 1 runs the wide PHY path while retaining the RX0 cap DAC.
 * Modes 2/3 select the other analog branch and bypass this capacitor pair.
 * A complete channel setup is required: individual digital register writes
 * do not update the PHY's PBUS analog-control tables. */
static inline unsigned rx_bandwidth_phy_mode(unsigned mhz) {
    return !mhz || mhz>23u ? 1u : 0u;
}
typedef struct { uint8_t dcap,mhz; } rx_bandwidth_point_t;
static inline uint8_t rx_bandwidth_dcap(unsigned mhz) {
    static const rx_bandwidth_point_t cal[]={
        /* C5: BBTOP 6/7; median noise FFTs at 2300/5500 MHz,
         * 80 MS/s IQ10, PHY channel mode 0. Approximate full width. */
        {0,23},{4,22},{8,21},{12,20},{16,18},{24,16},
        {32,15},{40,13},{48,12},{60,11}
    };
    const rx_bandwidth_point_t *curve=cal;
    unsigned count=sizeof(cal)/sizeof(cal[0]);
    /* Mode 1: noise sweeps at 2300/5500 MHz, checked with a fixed RF tone.
     * Approximate two-sided widths; retain mode 0 for the 11–23 MHz range. */
    static const rx_bandwidth_point_t wide[]={
        {0,48},{4,45},{8,42},{12,40},{16,37},{24,34},
        {32,30},{40,27},{48,25},{56,23},{60,22}
    };
    if(rx_bandwidth_phy_mode(mhz)) {
        curve=wide;count=sizeof(wide)/sizeof(wide[0]);
    }
    if(!mhz)return 0;
    if(mhz>=curve[0].mhz)return curve[0].dcap;
    if(mhz<=curve[count-1].mhz)return curve[count-1].dcap;
    for(unsigned i=1;i<count;i++)if(mhz>=curve[i].mhz) {
        unsigned span=curve[i-1].mhz-curve[i].mhz;
        return curve[i-1].dcap+((curve[i].dcap-curve[i-1].dcap)*(curve[i-1].mhz-mhz)+span/2)/span;
    }
    return curve[count-1].dcap;
}
