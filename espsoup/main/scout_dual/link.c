/* SPDX-License-Identifier: GPL-3.0-or-later
 * ESP-NOW CCMP unicast after an ephemeral P-256 ECDH pairing handshake.
 * Confirmation selects a nearby board; it does not authenticate a public identity. */
#include "link.h"
#include "esp_now.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"
#include "psa/crypto.h"
#include "mbedtls/platform_util.h"

scout_link_state_t scout_link;
bool scout_link_hold;
static void sent(const esp_now_send_info_t *info,esp_now_send_status_t status){(void)info;if(status==ESP_NOW_SEND_SUCCESS)scout_link.tx_ok++;else scout_link.tx_failed++;}
typedef struct {uint32_t version;uint8_t mac[6],key[16],auth[16];} saved_pair_t;
typedef struct {uint8_t source[6];int8_t rssi;uint16_t length;int64_t received_at;uint8_t data[LINK_MAX_PACKET];} inbox_t;
static saved_pair_t pair;
static QueueHandle_t inbox;
static uint8_t own_mac[6],public_key[65],candidate_key[65];
static psa_key_id_t private_key,auth_key;
static uint32_t nonce,peer_nonce,candidate_nonce;
static unsigned role;
static int64_t last_hello,last_poll,last_rx,scan_until,listen_until,auto_until,candidate_at;
static bool packet_mode,pending_pair,pending_commit;
static int64_t pair_until,pair_retry;
static const uint8_t broadcast[6]={255,255,255,255,255,255};
static uint32_t clock_nonce;
static int64_t clock_offset;
static struct {
    uint32_t id,crc;unsigned bytes,next,error,elapsed;
    int64_t t0,expires;
    bool active;
} server;
static struct {
    uint32_t id,crc,*out;unsigned words,bytes,elapsed,error;
    uint64_t mask;int64_t t0;bool active,complete;
} client;

static bool peer_valid(const uint8_t *mac) {
    return !(mac[0]&1) && memcmp(mac,"\0\0\0\0\0\0",6);
}
static bool add_peer(const uint8_t *mac,const uint8_t *key) {
    esp_now_peer_info_t p={.channel=6,.ifidx=WIFI_IF_STA,.encrypt=key!=NULL};memcpy(p.peer_addr,mac,6);
    if(key)memcpy(p.lmk,key,16);
    if(esp_now_is_peer_exist(mac))(void)esp_now_del_peer(mac);
    esp_err_t e=esp_now_add_peer(&p);
    if(e==ESP_OK && key) {
        esp_now_rate_config_t rate={.phymode=WIFI_PHY_MODE_11G,.rate=WIFI_PHY_RATE_6M};
        e=esp_now_set_peer_rate_config(mac,&rate);
    }
    scout_link.error=e;return e==ESP_OK;
}
static bool save_pair(void) {
    nvs_handle_t h;esp_err_t e=nvs_open("scout_link",NVS_READWRITE,&h);
    if(e==ESP_OK){e=nvs_set_blob(h,"peer_v1",&pair,sizeof(pair));if(e==ESP_OK)e=nvs_commit(h);nvs_close(h);}
    scout_link.error=e;return e==ESP_OK;
}
static void receive(const esp_now_recv_info_t *info,const uint8_t *data,int length) {
    scout_link.rx_packets++;
    if(!info || !data || length<LINK_HEADER+4 || length>LINK_MAX_PACKET)return;
    inbox_t message={.rssi=info->rx_ctrl?info->rx_ctrl->rssi:0,.length=(uint16_t)length,.received_at=esp_timer_get_time()};
    memcpy(message.source,info->src_addr,6);memcpy(message.data,data,(size_t)length);(void)xQueueSend(inbox,&message,0);
}
static bool key_init(void) {
    if(private_key)return true;
    if(psa_crypto_init()!=PSA_SUCCESS)return false;
    psa_key_attributes_t a=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a,PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));psa_set_key_bits(&a,256);
    psa_set_key_usage_flags(&a,PSA_KEY_USAGE_DERIVE);psa_set_key_algorithm(&a,PSA_ALG_ECDH);
    size_t size=0;
    return psa_generate_key(&a,&private_key)==PSA_SUCCESS &&
        psa_export_public_key(private_key,public_key,sizeof(public_key),&size)==PSA_SUCCESS && size==65;
}
static bool auth_init(void) {
    if(psa_crypto_init()!=PSA_SUCCESS)return false;
    if(auth_key)(void)psa_destroy_key(auth_key);
    auth_key=0;
    psa_key_attributes_t a=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a,PSA_KEY_TYPE_HMAC);psa_set_key_bits(&a,128);
    psa_set_key_usage_flags(&a,PSA_KEY_USAGE_SIGN_MESSAGE|PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&a,PSA_ALG_TRUNCATED_MAC(PSA_ALG_HMAC(PSA_ALG_SHA_256),16));
    return psa_import_key(&a,pair.auth,16,&auth_key)==PSA_SUCCESS;
}
static bool derive(const uint8_t *point,const uint8_t *mac,uint32_t other_nonce) {
    uint8_t seed[80]={0},hash[32];size_t size=0;
    if(!key_init() || psa_raw_key_agreement(PSA_ALG_ECDH,private_key,point,65,seed,32,&size)!=PSA_SUCCESS || size!=32)return false;
    memcpy(seed+32,"FPVScout-S3-C5",14);
    scout_put32(seed+46,role==LINK_S3?nonce:other_nonce);scout_put32(seed+50,role==LINK_C5?nonce:other_nonce);
    memcpy(seed+54,role==LINK_S3?own_mac:mac,6);memcpy(seed+60,role==LINK_C5?own_mac:mac,6);
    if(psa_hash_compute(PSA_ALG_SHA_256,seed,66,hash,sizeof(hash),&size)!=PSA_SUCCESS || size!=32)return false;
    pair=(saved_pair_t){.version=1};memcpy(pair.mac,mac,6);memcpy(pair.key,hash,16);memcpy(pair.auth,hash+16,16);
    mbedtls_platform_zeroize(seed,sizeof(seed));mbedtls_platform_zeroize(hash,sizeof(hash));
    peer_nonce=other_nonce;memcpy(scout_link.peer,mac,6);return auth_init() && add_peer(mac,pair.key);
}
static bool send_message(uint8_t type,const void *body,unsigned length,bool discovery) {
    uint8_t packet[LINK_MAX_PACKET];
    if(!discovery && (!auth_key || length>LINK_MAX_BODY-16))return false;
    unsigned size=link_encode(packet,type,(uint8_t)role,nonce,discovery?0:peer_nonce,
                              (uint32_t)(esp_timer_get_time()/1000),body,length);
    if(size && !discovery) {
        length+=16;size+=16;packet[20]=length;packet[21]=length>>8;
        size_t tag_size=0;
        if(psa_mac_compute(auth_key,PSA_ALG_TRUNCATED_MAC(PSA_ALG_HMAC(PSA_ALG_SHA_256),16),
                           packet,LINK_HEADER+length-16,packet+LINK_HEADER+length-16,16,&tag_size)!=PSA_SUCCESS || tag_size!=16)return false;
        scout_put32(packet+LINK_HEADER+length,scout_crc32(packet,LINK_HEADER+length));
    }
    if(!size)return false;
    esp_err_t error=esp_now_send(discovery?broadcast:pair.mac,packet,size);scout_link.error=error;
    if(error!=ESP_OK)return false;
    scout_link.sent++;return true;
}
static void enter_packet(bool enable) {
    if(enable==packet_mode)return;
    if(enable){
        /* Manual SDR tuning bypasses the Wi-Fi driver's cached channel. Force a
         * real retune before packet traffic, including when it already says 6. */
        (void)esp_wifi_set_promiscuous(false);
        (void)esp_now_deinit();
        (void)esp_wifi_stop();(void)esp_wifi_start();
        (void)esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE);
        (void)esp_wifi_set_channel(6,WIFI_SECOND_CHAN_NONE);
        esp_err_t error=esp_now_init();
        if(error==ESP_OK && add_peer(broadcast,NULL) && (!peer_valid(pair.mac) || add_peer(pair.mac,pair.key))) {
            error=esp_now_register_recv_cb(receive);
            if(error==ESP_OK)error=esp_now_register_send_cb(sent);
        } else if(error==ESP_OK)error=scout_link.error;
        scout_link.error=error;
        if(error!=ESP_OK){packet_mode=false;return;}
    }
    else (void)esp_wifi_set_promiscuous(true);
    packet_mode=enable;
}
void scout_link_init(void) {
#if CONFIG_IDF_TARGET_ESP32S3
    role=LINK_S3;
#else
    role=LINK_C5;
#endif
    nonce=esp_random();if(!nonce)nonce=1;
    ESP_ERROR_CHECK(esp_read_mac(own_mac,ESP_MAC_WIFI_STA));
    nvs_handle_t h;
    if(nvs_open("scout_link",NVS_READONLY,&h)==ESP_OK) {
        uint8_t mode=LINK_CONFIRM;(void)nvs_get_u8(h,"pair_mode",&mode);scout_link.mode=mode<=LINK_AUTO?mode:LINK_CONFIRM;
        size_t size=sizeof(pair);
        if(nvs_get_blob(h,"peer_v1",&pair,&size)==ESP_OK && size==sizeof(pair) && pair.version==1 && peer_valid(pair.mac))
            {scout_link.paired=true;memcpy(scout_link.peer,pair.mac,6);}
        nvs_close(h);
    }
    inbox=xQueueCreate(6,sizeof(inbox_t));
    if(!inbox){scout_link.error=ESP_ERR_NO_MEM;return;}
    esp_err_t e=esp_now_init();scout_link.error=e;if(e!=ESP_OK)return;
    if(!add_peer(broadcast,NULL) || (scout_link.paired && (!auth_init() || !add_peer(pair.mac,pair.key))))return;
    ESP_ERROR_CHECK(esp_now_register_recv_cb(receive));
    ESP_ERROR_CHECK(esp_now_register_send_cb(sent));
    if(!scout_link.paired && !key_init()){scout_link.error=ESP_FAIL;return;}
    scout_link.ready=true;auto_until=8000000;listen_until=8000000;
}
void scout_link_set_mode(unsigned mode) {
    if(mode>LINK_AUTO)return;
    nvs_handle_t h;esp_err_t e=nvs_open("scout_link",NVS_READWRITE,&h);
    if(e==ESP_OK){e=nvs_set_u8(h,"pair_mode",(uint8_t)mode);if(e==ESP_OK)e=nvs_commit(h);nvs_close(h);}
    scout_link.error=e;if(e==ESP_OK)scout_link.mode=mode;
}
void scout_link_confirm(void) {if(scout_link.candidate && !scout_link.pairing)scout_link.confirm_pending=true;}
void scout_link_pair_window(void) {auto_until=esp_timer_get_time()+8000000;listen_until=auto_until;}
void scout_link_forget(void) {
    if(role==LINK_S3 && scout_link.paired && scout_link.ready) {
        enter_packet(true);
        for(unsigned i=0;i<3;i++){send_message(LINK_FORGET,NULL,0,false);vTaskDelay(pdMS_TO_TICKS(10));}
    }
    nvs_handle_t h;esp_err_t e=nvs_open("scout_link",NVS_READWRITE,&h);
    if(e==ESP_OK){e=nvs_erase_key(h,"peer_v1");if(e==ESP_ERR_NVS_NOT_FOUND)e=ESP_OK;if(e==ESP_OK)e=nvs_commit(h);nvs_close(h);}
    scout_link.error=e;if(e!=ESP_OK)return;
    if(peer_valid(pair.mac))(void)esp_now_del_peer(pair.mac);
    if(auth_key){(void)psa_destroy_key(auth_key);auth_key=0;}
    memset(&pair,0,sizeof(pair));scout_link.paired=scout_link.online=scout_link.candidate=scout_link.pairing=false;pending_pair=pending_commit=false;peer_nonce=0;
    (void)key_init();scout_link_pair_window();
}
static void process(const inbox_t *packet,int64_t now,const scout_sweep_t *local,scout_sweep_t *remote) {
    link_message_t m;
    if(!link_decode(packet->data,packet->length,&m) || m.role==role || now-packet->received_at>2000000)return;
    uint32_t age=(uint32_t)(now/1000);bool known=scout_link.paired && !memcmp(packet->source,pair.mac,6);
    if(m.type==LINK_HELLO) {
        if(known){peer_nonce=m.nonce;return;}
        if(scout_link.paired || m.length!=65 || m.body[0]!=4 || !link_same_start(age,m.age_ms))return;
        if(role==LINK_S3) {
            if(pending_pair && memcmp(packet->source,pair.mac,6))return;
            scout_link.candidate=true;memcpy(scout_link.candidate_mac,packet->source,6);
            memcpy(candidate_key,m.body,65);candidate_nonce=m.nonce;candidate_at=now;scout_link.rssi=packet->rssi;
            if(scout_link.mode==LINK_AUTO && now<auto_until && !scout_link.pairing)scout_link.confirm_pending=true;
        }
        return;
    }
    if(m.type==LINK_PAIR && role==LINK_C5 && !scout_link.paired && m.length==75 &&
       !memcmp(m.body,own_mac,6) && scout_get32(m.body+71)==nonce && link_same_start(age,m.age_ms)) {
        if(derive(m.body+6,packet->source,m.nonce)){uint8_t done=0;pending_pair=true;send_message(LINK_ACK,&done,1,false);}
        return;
    }
    if(m.target!=nonce || memcmp(packet->source,pair.mac,6))return;
    if(!auth_key || m.length<16 || psa_mac_verify(auth_key,PSA_ALG_TRUNCATED_MAC(PSA_ALG_HMAC(PSA_ALG_SHA_256),16),
        packet->data,LINK_HEADER+m.length-16,m.body+m.length-16,16)!=PSA_SUCCESS)return;
    m.length-=16;
    if(m.type==LINK_FORGET && m.length==0){scout_link_forget();return;}
    if(clock_nonce!=m.nonce){clock_nonce=m.nonce;clock_offset=packet->received_at-(int64_t)m.age_ms*1000;}
    if(m.type==LINK_ACK && role==LINK_S3 && m.length==1) {
        peer_nonce=m.nonce;
        if(pending_pair && save_pair()){scout_link.paired=true;pending_pair=false;scout_link.pairing=false;scout_link.candidate=false;}
        if(scout_link.paired){pending_commit=m.body[0]==0;last_rx=packet->received_at;}
    } else if(m.type==LINK_COMMIT && role==LINK_C5 && (pending_pair || scout_link.paired)) {
        peer_nonce=m.nonce;
        if(pending_pair && save_pair()){scout_link.paired=true;pending_pair=false;}
        if(scout_link.paired){uint8_t done=1;send_message(LINK_ACK,&done,1,false);}
    } else if(m.type==LINK_POLL && role==LINK_C5 && scout_link.paired && local && m.length==0) {
        peer_nonce=m.nonce;if(now-last_rx>150000)scan_until=now+470000;
        last_rx=packet->received_at;scout_link.rssi=packet->rssi;listen_until=now+20000;
        uint8_t body[SCOUT_WIRE_BYTES];scout_encode(local,body);send_message(LINK_SWEEP,body,sizeof(body),false);
    } else if(m.type==LINK_SWEEP && role==LINK_S3 && scout_link.paired && remote && m.length==SCOUT_WIRE_BYTES) {
        scout_sweep_t result;
        if(scout_decode(m.body,&result) && result.sequence!=remote->sequence) {*remote=result;scout_link.received++;}
        peer_nonce=m.nonce;last_rx=packet->received_at;scout_link.rssi=packet->rssi;
    } else if(m.type==LINK_REQUEST && role==LINK_C5 && scout_link.paired && m.length==10) {
#if CONFIG_IDF_TARGET_ESP32C5
        uint32_t id=scout_get32(m.body);unsigned mhz=m.body[4]|(unsigned)m.body[5]<<8;
        unsigned count=m.body[6]|(unsigned)m.body[7]<<8,rate=m.body[8];
        if(!id || mhz<5362 || mhz>5965 || count<256 || count>16380 || (rate!=1 && rate!=2) || m.body[9])return;
        if(server.id!=id) {
            enter_packet(false);const uint32_t *words;int64_t start=esp_timer_get_time();
            bool ok=scout_radio_snapshot(mhz,count,rate,&words);
            server.elapsed=(unsigned)(esp_timer_get_time()-start);server.t0=scout_radio_last_t0;
            server.active=false;server.id=id;server.error=ok?0:1;server.bytes=ok?(count*20+7)/8:0;
            if(ok){link_pack_iq20(words,count,(uint8_t *)0x40820000u);server.crc=scout_crc32((const uint8_t *)0x40820000u,server.bytes);}
            enter_packet(true);
        }
        /* A duplicate request keeps an active transfer moving toward its tail. */
        if(!server.active || server.id!=id)server.next=0;
        server.active=true;server.expires=now+1500000;listen_until=now+1500000;
#endif
    } else if(m.type==LINK_CHUNK && role==LINK_S3 && client.active && m.length>=28 && scout_get32(m.body)==client.id) {
        unsigned offset=m.body[4]|(unsigned)m.body[5]<<8,bytes=m.body[6]|(unsigned)m.body[7]<<8;
        unsigned total=m.body[8]|(unsigned)m.body[9]<<8,error=m.body[10]|(unsigned)m.body[11]<<8;
        if(error){client.error=error;client.complete=true;return;}
        if(total!=(client.words*20+7)/8 || offset%LINK_RPC_CHUNK || bytes>LINK_RPC_CHUNK || offset+bytes>total || m.length!=28+bytes)return;
        unsigned expected=total-offset;if(expected>LINK_RPC_CHUNK)expected=LINK_RPC_CHUNK;if(bytes!=expected)return;
        memcpy((uint8_t *)client.out+offset,m.body+28,bytes);client.bytes=total;client.crc=scout_get32(m.body+20);
        client.t0=(int64_t)((uint64_t)scout_get32(m.body+12)|((uint64_t)scout_get32(m.body+16)<<32))+clock_offset;
        client.elapsed=scout_get32(m.body+24);client.mask|=UINT64_C(1)<<(offset/LINK_RPC_CHUNK);
        unsigned chunks=(total+LINK_RPC_CHUNK-1)/LINK_RPC_CHUNK;
        if(client.mask==(UINT64_C(1)<<chunks)-1)client.complete=true;
        last_rx=packet->received_at;
    }
}
static void server_step(int64_t now) {
#if CONFIG_IDF_TARGET_ESP32C5
    if(!server.active)return;
    if(now>server.expires){server.active=false;return;}
    uint8_t body[LINK_MAX_BODY-16];unsigned count=server.bytes-server.next;
    if(count>LINK_RPC_CHUNK)count=LINK_RPC_CHUNK;
    memset(body,0,28);scout_put32(body,server.id);body[4]=server.next;body[5]=server.next>>8;
    body[6]=count;body[7]=count>>8;body[8]=server.bytes;body[9]=server.bytes>>8;body[10]=server.error;
    scout_put32(body+12,(uint32_t)server.t0);scout_put32(body+16,(uint32_t)((uint64_t)server.t0>>32));
    scout_put32(body+20,server.crc);scout_put32(body+24,server.elapsed);
    if(count)memcpy(body+28,(const uint8_t *)0x40820000u+server.next,count);
    if(!send_message(LINK_CHUNK,body,28+count,false))return;
    server.next+=count;
    if(server.error || server.next>=server.bytes){server.active=false;listen_until=now+20000;}
#else
    (void)now;
#endif
}
bool scout_link_step(int64_t now,const scout_sweep_t *local,scout_sweep_t *remote,bool paused) {
    if(!scout_link.ready)return false;
    if(paused){packet_mode=false;return false;}
    bool window=server.active || now<listen_until || now%500000>=400000;
    if(role==LINK_C5 && !server.active && last_rx && now-last_rx<2000000)window=now<listen_until || now>=scan_until;
    /* Reacquisition occasionally spans an entire peer cycle, avoiding phase lockout. */
    if(role==LINK_C5 && now-last_rx>=2000000 && now%5000000<600000)window=true;
    if(scout_link_hold)window=true;
    if(uxQueueMessagesWaiting(inbox)>0){window=true;if(listen_until<now+20000)listen_until=now+20000;}
    enter_packet(window);
    inbox_t packet;while(xQueueReceive(inbox,&packet,0))process(&packet,now,local,remote);
    if(scout_link.candidate && now-candidate_at>5000000)scout_link.candidate=false;
    if(server.active){window=true;enter_packet(true);}
    if(window) {
        server_step(now);
        if(now-last_hello>=250000) {
            send_message(LINK_HELLO,scout_link.paired?NULL:public_key,scout_link.paired?0:65,true);last_hello=now;
        }
        if(role==LINK_S3 && scout_link.confirm_pending && scout_link.candidate && !scout_link.paired) {
            if(derive(candidate_key,scout_link.candidate_mac,candidate_nonce)) {
                pending_pair=true;scout_link.pairing=true;pair_until=now+10000000;pair_retry=0;
            }
            scout_link.confirm_pending=false;
        }
        if(role==LINK_S3 && pending_pair && !scout_link.paired) {
            if(now>=pair_until){pending_pair=false;scout_link.pairing=false;scout_link.error=ESP_ERR_TIMEOUT;}
            else if(now>=pair_retry) {
                uint8_t request[75];memcpy(request,pair.mac,6);memcpy(request+6,public_key,65);scout_put32(request+71,candidate_nonce);
                send_message(LINK_PAIR,request,sizeof(request),true);pair_retry=now+100000;
            }
        }
        if(role==LINK_S3 && scout_link.paired && peer_nonce && now-last_poll>=20000) {
            if(pending_commit)send_message(LINK_COMMIT,NULL,0,false);
            send_message(LINK_POLL,NULL,0,false);last_poll=now;
        }
        if(role==LINK_C5 && pending_pair && now-last_poll>=100000){uint8_t done=0;send_message(LINK_ACK,&done,1,false);last_poll=now;}
    }
    scout_link.online=scout_link.paired && last_rx>0 && now-last_rx<2000000;
    return window;
}
const char *scout_link_snapshot(unsigned mhz,unsigned n,unsigned rate,uint32_t *out,unsigned *elapsed,int64_t *capture_t0) {
#if CONFIG_IDF_TARGET_ESP32S3
    if(!scout_link.ready || !scout_link.paired || !scout_link.online || !peer_nonce)return "ERR no C5 link\n";
    if(!out || !elapsed || !capture_t0 || n<256 || n>16380 || mhz<5362 || mhz>5965 || (rate!=1 && rate!=2))return "ERR snapshot args\n";
    bool previous=packet_mode;enter_packet(true);
    memset(&client,0,sizeof(client));client.active=true;client.id=esp_random();if(!client.id)client.id=1;
    client.out=out;client.words=n;uint8_t request[10]={0};scout_put32(request,client.id);
    request[4]=mhz;request[5]=mhz>>8;request[6]=n;request[7]=n>>8;request[8]=rate;
    int64_t end=esp_timer_get_time()+1200000,retry=0;bool interrupted=false;
    do {
        int64_t now=esp_timer_get_time();
        if(now>=retry){send_message(LINK_REQUEST,request,sizeof(request),false);retry=now+220000;}
        inbox_t message;while(xQueueReceive(inbox,&message,0))process(&message,now,NULL,NULL);
        if(client.complete)break;
        if(scout_display_touch_pending()){interrupted=true;break;}
        vTaskDelay(pdMS_TO_TICKS(1));
    }while(esp_timer_get_time()<end);
    client.active=false;enter_packet(previous);
    if(!client.complete)return interrupted?"ERR C5 snapshot interrupted\n":"ERR C5 snapshot timeout\n";
    if(client.error)return "ERR C5 capture failed\n";
    if(scout_crc32((const uint8_t *)out,client.bytes)!=client.crc)return "ERR C5 snapshot CRC\n";
    link_unpack_iq20(out,n);*elapsed=client.elapsed;*capture_t0=client.t0;return NULL;
#else
    (void)mhz;(void)n;(void)rate;(void)out;(void)elapsed;(void)capture_t0;return "ERR S3 only\n";
#endif
}
