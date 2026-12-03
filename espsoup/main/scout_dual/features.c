/* SPDX-License-Identifier: GPL-3.0-or-later
 * S3 listener lifecycle adapted from SignalScout's scout_remote_id.h.
 * IQ classifier/math provenance: rust-scout/src/digital.rs. */
#include "scout_dual.h"
#include "features.h"
#include "ui_state.h"
#include "rid_decode.h"
#include "control_decode.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include <stdatomic.h>
#include <math.h>

feature_state_t scout_features;
static QueueHandle_t inbox;
static atomic_uint wifi_frames,ble_frames;
static atomic_bool ble_ready;
static wifi_promiscuous_filter_t saved_filter;
static int64_t window_until,channel_until;
static unsigned channel_index;

static void wifi_receive(void *buf,wifi_promiscuous_pkt_type_t type) {
    if(type!=WIFI_PKT_MGMT) return;
    const wifi_promiscuous_pkt_t *frame=buf;
    if(frame->rx_ctrl.rx_state || frame->rx_ctrl.sig_len<28) return;
    atomic_fetch_add(&wifi_frames,1);
    feature_rid_packet_t p={.rssi=frame->rx_ctrl.rssi,.channel=frame->rx_ctrl.channel};
    p.transport=(uint8_t)rid_wifi(frame->payload,frame->rx_ctrl.sig_len-4,p.id);
    if(p.transport) {memcpy(p.source,frame->payload+10,6);(void)xQueueSend(inbox,&p,0);}
}
static int ble_receive(struct ble_gap_event *event,void *arg) {
    (void)arg;const uint8_t *data,*address;size_t size;int8_t rssi;
    if(event->type==BLE_GAP_EVENT_EXT_DISC) {
        const struct ble_gap_ext_disc_desc *p=&event->ext_disc;
        if(p->data_status!=BLE_GAP_EXT_ADV_DATA_STATUS_COMPLETE)return 0;
        data=p->data;size=p->length_data;address=p->addr.val;rssi=p->rssi;
    } else if(event->type==BLE_GAP_EVENT_DISC) {
        const struct ble_gap_disc_desc *p=&event->disc;
        data=p->data;size=p->length_data;address=p->addr.val;rssi=p->rssi;
    } else return 0;
    atomic_fetch_add(&ble_frames,1);
    feature_rid_packet_t p={.transport=3,.rssi=rssi};
    if(rid_ble(data,size,p.id)) {memcpy(p.source,address,6);(void)xQueueSend(inbox,&p,0);}
    return 0;
}
static void ble_sync(void) {atomic_store(&ble_ready,true);}
static void ble_task(void *arg) {(void)arg;nimble_port_run();nimble_port_freertos_deinit();}
static void ble_pause(void) {if(ble_gap_disc_active())(void)ble_gap_disc_cancel();}
static bool ble_listen(void) {
    if(!atomic_load(&ble_ready))return false;
    const struct ble_gap_ext_disc_params passive={.itvl=160,.window=160,.passive=1};
    return ble_gap_ext_disc(BLE_OWN_ADDR_PUBLIC,0,0,0,0,0,&passive,&passive,ble_receive,NULL)==0;
}
void scout_features_mode(unsigned page) {
    bool want=page==UI_RID;
    if(want==scout_features.rid_active)return;
    if(!want) {
        (void)esp_wifi_set_promiscuous(false);
        if(scout_features.ble_available) {ble_pause();if(nimble_port_stop()==0)(void)nimble_port_deinit();}
        (void)esp_wifi_set_promiscuous_rx_cb(NULL);
        (void)esp_wifi_set_promiscuous_filter(&saved_filter);
        scout_features.rid_active=false;scout_features.ble_window=false;scout_features.ble_available=false;
        /* Restore the packet driver/PHY after manual SDR tuning or BLE ownership. */
        ESP_ERROR_CHECK(esp_wifi_stop());ESP_ERROR_CHECK(esp_wifi_start());
        ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
        return;
    }
    if(!inbox)inbox=xQueueCreate(12,sizeof(feature_rid_packet_t));
    if(!inbox) {scout_features.rid_error=ESP_ERR_NO_MEM;return;}
    xQueueReset(inbox);
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(false));
    ESP_ERROR_CHECK(esp_wifi_stop());ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_get_promiscuous_filter(&saved_filter));
    const wifi_promiscuous_filter_t filter={.filter_mask=WIFI_PROMIS_FILTER_MASK_MGMT};
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(wifi_receive));
    ESP_ERROR_CHECK(esp_wifi_set_channel(6,WIFI_SECOND_CHAN_NONE));
    atomic_store(&ble_ready,false);
    esp_err_t error=nimble_port_init();
    scout_features.ble_available=error==ESP_OK;scout_features.rid_error=error;
    if(error==ESP_OK) {ble_hs_cfg.sync_cb=ble_sync;nimble_port_freertos_init(ble_task);}
    scout_features.rid_active=true;scout_features.ble_window=false;
    channel_until=0;window_until=esp_timer_get_time()+2000000;
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
}
void scout_features_poll(int64_t now) {
    if(!scout_features.rid_active)return;
    if(scout_features.ble_available && now>=window_until) {
        if(scout_features.ble_window) {
            ble_pause();(void)esp_wifi_set_promiscuous(true);scout_features.ble_window=false;channel_until=0;
        } else {
            (void)esp_wifi_set_promiscuous(false);scout_features.ble_window=ble_listen();
            if(!scout_features.ble_window)(void)esp_wifi_set_promiscuous(true);
        }
        window_until=now+2000000;
    }
    if(!scout_features.ble_window && now>=channel_until) {
        static const uint8_t channels[]={6,1,11,6,2,3,4,5,7,8,9,10,12,13};
        unsigned channel=channels[channel_index++%sizeof(channels)];
        esp_err_t e=esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE);
        if(e==ESP_OK)scout_features.rid_channel=channel;
        channel_until=now+(channel==6?477000:231000);
    }
    feature_rid_packet_t packet;
    while(xQueueReceive(inbox,&packet,0)) {
        unsigned slot=0;
        for(unsigned i=0;i<4;i++) {
            feature_rid_packet_t *old=&scout_features.aircraft[i].packet;
            if(scout_features.aircraft[i].seen && ((!memcmp(old->source,packet.source,6) && old->transport==packet.transport) ||
                (packet.id[0] && !strcmp(old->id,packet.id)))) {slot=i;break;}
            if(scout_features.aircraft[i].seen<scout_features.aircraft[slot].seen)slot=i;
        }
        scout_features.aircraft[slot].packet=packet;scout_features.aircraft[slot].seen=now;scout_features.rid_reports++;
        if(packet.transport==3){scout_features.ble_reports++;scout_features.latest_ble_rssi=packet.rssi;}
        else{scout_features.latest_wifi_rssi=packet.rssi;scout_features.latest_wifi_channel=packet.channel;}
        unsigned mhz=packet.transport==3?0:2407+packet.channel*5;
        scout_display_record(packet.transport==3?UI_RID_BLE:UI_RID_WIFI,mhz,packet.rssi,packet.id,now);
    }
    scout_features.wifi_frames=atomic_load(&wifi_frames);scout_features.ble_frames=atomic_load(&ble_frames);
}

#include "control_ddc.h"
static unsigned control_step_index,control_phase;
static int control_level(control_quality_t q) {
    int value=(int)lrintf(10*log10f(fmaxf((float)q.power/(2*512*512),1e-12f)));
    return value>0?0:value<-120?-120:value;
}
void scout_control_step(int64_t now) {
    if(now-scout_features.elrs_at>=8000000)scout_features.elrs_hops=0;
    if(now-scout_features.dji_at>=8000000)scout_features.dji_matches=0;
    unsigned block=control_step_index/21,slot=control_step_index%21;
    bool ofdm=slot==20;
    unsigned mhz=ofdm?2410+21*block:2400+((block*20+slot)*19+control_phase)%80;
    const uint32_t *words;control_quality_t quality;
    if(!scout_radio_snapshot(mhz,ofdm?12288:10369,ofdm?1:6,&words))scout_features.control_errors++;
    else if(ofdm) {
        if(control_timing(words,12288,&quality)) {
            if(abs((int)scout_features.dji_mhz-(int)mhz)>5)scout_features.dji_matches=0;
            scout_features.dji_mhz=mhz;scout_features.dji_at=now;scout_features.dji_level=control_level(quality);
            scout_features.dji_score=quality.coherence;
            if(scout_features.dji_matches<2)scout_features.dji_matches++;
            if(scout_features.dji_matches>=2)scout_display_record(UI_DJI,mhz,scout_features.dji_level,NULL,now);
        }
    } else {
        const uint32_t *ddc=control_ddc(words,1280);
        unsigned sf=control_chirps(ddc,1280,control_sine,&quality);
        if(sf) {
            if(sf!=scout_features.elrs_sf)scout_features.elrs_hops=0;
            if(!scout_features.elrs_hops)scout_features.elrs_hops=1;
            else if(abs((int)scout_features.elrs_mhz-(int)mhz)>=2)scout_features.elrs_hops=2;
            scout_features.elrs_mhz=mhz;scout_features.elrs_sf=sf;scout_features.elrs_at=now;
            scout_features.elrs_level=control_level(quality);scout_features.elrs_score=quality.coherence;
            if(scout_features.elrs_hops>=2)scout_display_record(UI_ELRS,mhz,scout_features.elrs_level,NULL,now);
        }
    }
    if(++control_step_index>=84){control_step_index=0;control_phase=(control_phase+7)%80;scout_features.control_passes++;}
}
