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
#if CONFIG_IDF_TARGET_ESP32S3
void scout_display_init(void);
void scout_display_tick(void);
void scout_display_input(void);
bool scout_display_touch_pending(void);
bool scout_display_packet_radio(void);
void scout_display_update(const scout_sweep_t *local, const scout_sweep_t *remote, bool live);
void scout_display_history(const scout_sweep_t *s, bool remote);
#endif
