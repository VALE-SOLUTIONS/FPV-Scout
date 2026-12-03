/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "wire.h"
#define SCOUT_NFFT 256
void scout_radio_init(void);
bool scout_radio_capture(unsigned mhz, const uint32_t **words);
bool scout_radio_snapshot(unsigned mhz, unsigned n, unsigned rate, const uint32_t **words);
extern int64_t scout_radio_last_t0;
void scout_scan_init(scout_sweep_t *s, unsigned low, unsigned high);
bool scout_scan_step(scout_sweep_t *completed);
