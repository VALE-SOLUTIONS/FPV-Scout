/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#include <stdbool.h>
/* Relative spectral contrast in 0.01 dB. This is neither dBm nor VTX watts.
 * shortcut: uncalibrated 3..30 dB display scale; calibrate with real RF measurements.
 */
/* Geiger-style mean flash rate: 1 Hz at or below lo, 30 Hz at or above hi. */
static unsigned scout_indicator_scale(int32_t value,int32_t lo,int32_t hi) {
    if(value<=lo)return 1;
    if(value>=hi)return 30;
    return 1+(unsigned)(value-lo)*29/(unsigned)(hi-lo);
}
static unsigned scout_indicator_rate(bool active,int32_t contrast,int64_t age) {
    if(!active || age<0 || age>5000000)return 0;
    return scout_indicator_scale(contrast,300,3000);
}
