/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "scout_dual.h"
#include "dsps_fft2r.h"
#include "esp_err.h"
#include "esp_timer.h"
#include <math.h>

static float samples[2*SCOUT_NFFT] __attribute__((aligned(16)));
static float window[SCOUT_NFFT];
static scout_sweep_t work;
static unsigned step;
static int64_t started;

void scout_scan_init(scout_sweep_t *s, unsigned low, unsigned high) {
    *s = (scout_sweep_t){.low=low, .high=high};
    work = *s; memset(work.level, SCOUT_MISSING, sizeof(work.level));
    memset(s->level, SCOUT_MISSING, sizeof(s->level));
    ESP_ERROR_CHECK(dsps_fft2r_init_fc32(NULL, SCOUT_NFFT));
    for (unsigned i = 0; i < SCOUT_NFFT; i++) window[i] = 0.5f*(1-cosf(2*M_PI*i/SCOUT_NFFT));
    started = esp_timer_get_time();
}

bool scout_scan_step(scout_sweep_t *completed) {
    const bool local = work.low == 2400;
    /* Four overlapping 32 MHz usable windows cover 2400..2484 MHz.
     * C5 uses 30 centers and their central 20 MHz to cover 5362..5945 MHz. */
    unsigned mhz = local ? 2412 + 20*step : 5372 + 20*step;
    const uint32_t *words;
    if (scout_radio_capture(mhz, &words)) {
        float mean_i=0, mean_q=0;
        for (unsigned i = 0; i < SCOUT_NFFT; i++) {
            mean_i += (int32_t)(words[i]<<22)>>22;
            mean_q += (int32_t)(words[i]<<12)>>22;
        }
        mean_i /= SCOUT_NFFT; mean_q /= SCOUT_NFFT;
        for (unsigned i = 0; i < SCOUT_NFFT; i++) {
            samples[2*i] = (((int32_t)(words[i]<<22)>>22)-mean_i)*window[i]/512;
            samples[2*i+1] = (((int32_t)(words[i]<<12)>>22)-mean_q)*window[i]/512;
        }
        ESP_ERROR_CHECK(dsps_fft2r_fc32(samples, SCOUT_NFFT));
        ESP_ERROR_CHECK(dsps_bit_rev_fc32(samples, SCOUT_NFFT));
        for (int offset = local ? -102 : -64; offset < (local ? 103 : 64); offset++) {
            if (offset >= -2 && offset <= 2) continue; /* Removed DC, covered by neighboring windows. */
            int khz = (int)mhz*1000 + offset*40000/SCOUT_NFFT;
            if (khz < work.low*1000 || khz > work.high*1000) continue;
            unsigned k = (unsigned)(offset+SCOUT_NFFT)%SCOUT_NFFT;
            float re=samples[2*k], im=samples[2*k+1];
            float power=(re*re+im*im)/(2.0f*128*128);
            int db = (int)lrintf(10*log10f(fmaxf(power, 1e-12f)));
            if (db < -120) db = -120;
            if (db > 0) db = 0;
            unsigned bin=scout_bin((unsigned)khz, work.low, work.high);
            if (bin < SCOUT_BINS && db > work.level[bin]) work.level[bin] = db;
        }
    } else work.errors++;
    if (++step < (local ? 4u : 30u)) return false;
    work.sequence++; work.sweep_us = (uint32_t)(esp_timer_get_time()-started);
    *completed = work;
    memset(work.level, SCOUT_MISSING, sizeof(work.level));
    step=0; started=esp_timer_get_time();
    return true;
}
