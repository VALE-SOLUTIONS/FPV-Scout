/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "scout_dual.h"
#include "link_wire.h"
typedef struct {
    bool ready,paired,online,candidate,confirm_pending,pairing;
    unsigned mode;
    uint8_t peer[6],candidate_mac[6];
    int error,rssi;
    uint32_t received,sent,rx_packets,tx_ok,tx_failed;
} scout_link_state_t;
extern scout_link_state_t scout_link;
void scout_link_init(void);
extern bool scout_link_hold;
/* Returns true only while normal packet RX/TX owns the radio. */
bool scout_link_step(int64_t now,const scout_sweep_t *local,scout_sweep_t *remote,bool paused);
void scout_link_set_mode(unsigned mode);
void scout_link_confirm(void);
void scout_link_forget(void);
void scout_link_pair_window(void);
/* Same raw IQ10 words as the local backend; null on success, bounded failure. */
const char *scout_link_snapshot(unsigned mhz,unsigned n,unsigned rate,uint32_t *out,unsigned *elapsed,int64_t *capture_t0);
