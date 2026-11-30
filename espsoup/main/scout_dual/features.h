/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct {
    uint8_t source[6],transport,channel;
    int8_t rssi;
    char id[21];
} feature_rid_packet_t;
typedef struct {
    bool rid_active,ble_window,ble_available;
    int rid_error;
    int8_t latest_ble_rssi,latest_wifi_rssi;
    uint8_t latest_wifi_channel;
    uint32_t ble_reports;
    uint32_t wifi_frames,ble_frames,rid_reports,control_passes,control_errors;
    unsigned rid_channel,elrs_hops,elrs_mhz,elrs_sf,elrs_score,dji_matches,dji_mhz,dji_score;
    int elrs_level,dji_level;
    int64_t elrs_at,dji_at;
    struct {feature_rid_packet_t packet;int64_t seen;} aircraft[4];
} feature_state_t;
extern feature_state_t scout_features;
void scout_features_mode(unsigned page);
void scout_features_poll(int64_t now);
void scout_control_step(int64_t now);
void scout_display_record(unsigned kind,unsigned mhz,int level,const char *id,int64_t now);
unsigned scout_display_page(void);
void scout_display_command(const char *line);
