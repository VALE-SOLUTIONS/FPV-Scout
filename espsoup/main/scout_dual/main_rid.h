/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
static scout_rid_state_t port_rid;
static void scout_rid_poll(int64_t now) {
    scout_features_poll(now);
    scout_rid=&port_rid;
    port_rid.matches=scout_features.rid_reports;
    port_rid.ble_enabled=scout_features.ble_available;
    port_rid.ble_window=scout_features.ble_window;
    port_rid.channel=scout_features.rid_channel;
    for(unsigned i=0;i<SCOUT_RID_CAPACITY;i++) {
        memcpy(&port_rid.aircraft[i].packet,&scout_features.aircraft[i].packet,sizeof(scout_rid_packet_t));
        port_rid.aircraft[i].seen=scout_features.aircraft[i].seen;
    }
    port_rid.ble_matches=scout_features.ble_reports;
    port_rid.latest_ble_rssi=scout_features.latest_ble_rssi;
    port_rid.latest_wifi_rssi=scout_features.latest_wifi_rssi;
    port_rid.latest_wifi_channel=scout_features.latest_wifi_channel;
}
static void scout_rid_start(void){scout_features_mode(UI_RID);scout_rid_poll(esp_timer_get_time());}
static void scout_rid_suspend(void){scout_features_mode(UI_HOME);}
static void scout_rid_stop(void){scout_rid_suspend();}
static unsigned scout_rid_frames(void){return scout_features.wifi_frames;}
static unsigned scout_rid_ble_frames(void){return scout_features.ble_frames;}
