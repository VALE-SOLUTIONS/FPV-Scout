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
#include "esp_partition.h"
#include "esp_system.h"
#include "driver/uart.h"
#include <stddef.h>
#if CONFIG_IDF_TARGET_ESP32C5
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "driver/gpio.h"
#define OTA_BOOT_GPIO 28   /* BOOT on the XIAO, SuperMini and C5 Mini (the C5 boot strap) */
#define OTA_CHIP_ID 23
#else
#define OTA_CHIP_ID 23     /* the S3 sends images built for the ESP32-C5 */
#endif

scout_link_state_t scout_link;
bool scout_link_hold;
static void sent(const esp_now_send_info_t *info,esp_now_send_status_t status){(void)info;if(status==ESP_NOW_SEND_SUCCESS)scout_link.tx_ok++;else scout_link.tx_failed++;}
typedef struct {uint32_t version;uint8_t mac[6],key[16],auth[16];} saved_pair_t;
typedef struct {uint8_t source[6];int8_t rssi;bool wired;uint16_t length;int64_t received_at;uint8_t data[LINK_MAX_PACKET];} inbox_t;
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

/* Firmware update: the C5 receives into its spare OTA slot; the S3 sends from "c5fw". */
static struct {
    uint32_t session,size,next;
    uint8_t sha[32];
    psa_hash_operation_t hash;
    bool hashing,acked;
    int64_t last,retry,restart_at;
    unsigned flags;
#if CONFIG_IDF_TARGET_ESP32C5
    esp_ota_handle_t handle;bool open;
    const esp_partition_t *part;
#else
    const uint8_t *image;
#endif
} ota;
#if CONFIG_IDF_TARGET_ESP32C5
static int64_t window_until,boot_down_at;   /* BOOT-hold update window */
#else
static int64_t window_seen_at;              /* last C5 report of an open window */
#endif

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
    if(scout_link.transport==LINK_WIRED) {
        /* The wire is the trust boundary: CRC-framed, no radio, no pairing keys. */
        if(discovery && type!=LINK_HELLO)return false;
        unsigned size=link_encode(packet,type,(uint8_t)role,nonce,discovery?0:peer_nonce,
                                  (uint32_t)(esp_timer_get_time()/1000),discovery?NULL:body,discovery?0:length);
        if(!size || uart_write_bytes(UART_NUM_1,packet,size)!=(int)size)return false;
        scout_link.sent++;return true;
    }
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
static void ota_set(unsigned state,unsigned error) {
    scout_link.ota_state=state;scout_link.ota_error=error;
    scout_link.ota_done=ota.next;scout_link.ota_total=ota.size;
}
static void ota_fail(unsigned error) {
    if(ota.hashing){(void)psa_hash_abort(&ota.hash);ota.hashing=false;}
#if CONFIG_IDF_TARGET_ESP32C5
    if(ota.open){(void)esp_ota_abort(ota.handle);ota.open=false;}
#endif
    ota_set(LINK_OTA_FAILED,error);
    printf("SCOUT OTA failed: %s\n",link_ota_error_text(error));
}
#if CONFIG_IDF_TARGET_ESP32C5
static void ota_status(void) {
    uint8_t body[LINK_OTA_STATUS_BYTES]={0};
    scout_put32(body,ota.session);scout_put32(body+4,ota.next);
    body[8]=scout_link.ota_state;body[9]=scout_link.ota_error;body[10]=esp_timer_get_time()<window_until;
    send_message(LINK_OTA_STATUS,body,sizeof(body),false);
}
static void ota_begin(const uint8_t *body,int64_t now) {
    uint32_t session=scout_get32(body),size=scout_get32(body+4);
    if(session && session==ota.session){ota_status();return;}   /* repeated BEGIN */
    if(scout_link.ota_state==LINK_OTA_RECEIVING)ota_fail(LINK_OTA_TIMEOUT);
    ota.session=session;ota.size=size;ota.next=0;memcpy(ota.sha,body+12,32);
    if(!session || !link_ota_allowed(body[8],now,window_until))ota_fail(LINK_OTA_DENIED);
    else if(!(ota.part=esp_ota_get_next_update_partition(NULL)))ota_fail(LINK_OTA_NO_SLOT);
    else if(!size || size>ota.part->size)ota_fail(LINK_OTA_TOO_BIG);
    /* Sequential writes erase each sector as it is reached, so BEGIN answers at once. */
    else if(esp_ota_begin(ota.part,OTA_WITH_SEQUENTIAL_WRITES,&ota.handle)!=ESP_OK)ota_fail(LINK_OTA_FLASH);
    else {
        ota.open=true;ota.hash=psa_hash_operation_init();
        ota.hashing=psa_hash_setup(&ota.hash,PSA_ALG_SHA_256)==PSA_SUCCESS;
        if(!ota.hashing)ota_fail(LINK_OTA_FLASH);
        else {ota.last=now;ota_set(LINK_OTA_RECEIVING,LINK_OTA_OK);printf("SCOUT OTA receiving %lu bytes\n",(unsigned long)size);}
    }
    ota_status();
}
static void ota_data(const uint8_t *body,unsigned length,int64_t now) {
    if(scout_get32(body)!=ota.session)return;
    if(scout_link.ota_state!=LINK_OTA_RECEIVING){ota_status();return;}
    uint32_t offset=scout_get32(body+4);unsigned bytes=length-8;ota.last=now;
    if(offset==ota.next && bytes && offset+bytes<=ota.size) {
        if(esp_ota_write(ota.handle,body+8,bytes)!=ESP_OK || psa_hash_update(&ota.hash,body+8,bytes)!=PSA_SUCCESS)ota_fail(LINK_OTA_FLASH);
        else ota.next+=bytes;
    }
    if(scout_link.ota_state==LINK_OTA_RECEIVING && ota.next==ota.size) {
        uint8_t digest[32];size_t size=0;
        bool same=psa_hash_finish(&ota.hash,digest,sizeof(digest),&size)==PSA_SUCCESS && size==32 && !memcmp(digest,ota.sha,32);
        ota.hashing=false;
        if(!same)ota_fail(LINK_OTA_HASH);
        else {
            esp_err_t error=esp_ota_end(ota.handle);ota.open=false;   /* verifies the image */
            if(error!=ESP_OK)ota_fail(LINK_OTA_IMAGE);
            else if(esp_ota_set_boot_partition(ota.part)!=ESP_OK)ota_fail(LINK_OTA_FLASH);
            else {ota_set(LINK_OTA_DONE,LINK_OTA_OK);ota.restart_at=now+1500000;printf("SCOUT OTA complete, restarting\n");}
        }
    }
    if(scout_link.ota_state==LINK_OTA_RECEIVING)ota_set(LINK_OTA_RECEIVING,LINK_OTA_OK);
    ota_status();
}
#endif
static void uart_task(void *arg) {
    (void)arg;static link_stream_t stream;static inbox_t message;uint8_t chunk[256];
    for(;;) {
        int count=uart_read_bytes(UART_NUM_1,chunk,sizeof(chunk),pdMS_TO_TICKS(20));
        for(int i=0;i<count;i++) {
            unsigned size=link_stream_push(&stream,chunk[i]);
            if(!size)continue;
            memset(&message,0,offsetof(inbox_t,data));message.wired=true;message.length=(uint16_t)size;
            message.received_at=esp_timer_get_time();memcpy(message.data,stream.buf,size);
            (void)xQueueSend(inbox,&message,pdMS_TO_TICKS(50));
        }
    }
}
static void save_transport(unsigned transport) {
    nvs_handle_t h;esp_err_t e=nvs_open("scout_link",NVS_READWRITE,&h);
    if(e==ESP_OK){e=nvs_set_u8(h,"transport",(uint8_t)transport);if(e==ESP_OK)e=nvs_commit(h);nvs_close(h);}
    scout_link.error=e;
}
/* Switching transport restarts the board, so the radio is never initialised in wired mode. */
static void switch_transport(unsigned transport) {
    if(transport>LINK_WIRELESS || transport==scout_link.transport)return;
    save_transport(transport);
    printf("SCOUT link switching to %s, restarting\n",transport==LINK_WIRED?"wired":"wireless");
    vTaskDelay(pdMS_TO_TICKS(100));esp_restart();
}
void scout_link_set_transport(unsigned transport) {
    if(transport>LINK_WIRELESS || transport==scout_link.transport)return;
    if(role==LINK_S3 && scout_link.ready && peer_nonce) {   /* tell the C5 first, over the current link */
        uint8_t body=(uint8_t)transport;
        if(scout_link.transport==LINK_WIRELESS)enter_packet(true);
        for(unsigned i=0;i<3;i++){send_message(LINK_TRANSPORT,&body,1,false);vTaskDelay(pdMS_TO_TICKS(30));}
    }
    switch_transport(transport);
}
void scout_link_init(void) {
#if CONFIG_IDF_TARGET_ESP32S3
    role=LINK_S3;
#else
    role=LINK_C5;
#endif
    nonce=esp_random();if(!nonce)nonce=1;
    ESP_ERROR_CHECK(esp_read_mac(own_mac,ESP_MAC_WIFI_STA));
    uint8_t transport=0xff;
    nvs_handle_t h;
    if(nvs_open("scout_link",NVS_READONLY,&h)==ESP_OK) {
        uint8_t mode=LINK_CONFIRM;(void)nvs_get_u8(h,"pair_mode",&mode);scout_link.mode=mode<=LINK_AUTO?mode:LINK_CONFIRM;
        size_t size=sizeof(pair);
        if(nvs_get_blob(h,"peer_v1",&pair,&size)==ESP_OK && size==sizeof(pair) && pair.version==1 && peer_valid(pair.mac))
            {scout_link.paired=true;memcpy(scout_link.peer,pair.mac,6);}
        if(nvs_get_u8(h,"transport",&transport)!=ESP_OK)transport=0xff;
        nvs_close(h);
    }
    /* Wired by default; a board already paired over the air before this setting existed stays wireless. */
    scout_link.transport=transport<=LINK_WIRELESS?transport:scout_link.paired?LINK_WIRELESS:LINK_WIRED;
#if CONFIG_IDF_TARGET_ESP32C5
    const gpio_config_t boot={.pin_bit_mask=1ULL<<OTA_BOOT_GPIO,.mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_ENABLE};
    (void)gpio_config(&boot);
#endif
    inbox=xQueueCreate(6,sizeof(inbox_t));
    if(!inbox){scout_link.error=ESP_ERR_NO_MEM;return;}
    const uart_config_t uart={.baud_rate=LINK_UART_BAUD,.data_bits=UART_DATA_8_BITS,.parity=UART_PARITY_DISABLE,
        .stop_bits=UART_STOP_BITS_1,.flow_ctrl=UART_HW_FLOWCTRL_DISABLE,.source_clk=UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_1,&uart));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_1,CONFIG_SCOUT_LINK_TX,CONFIG_SCOUT_LINK_RX,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_1,8192,0,0,NULL,0));
    /* The C5 always listens on the wire so a wired S3 can pull it out of wireless mode. */
    if((role==LINK_C5 || scout_link.transport==LINK_WIRED) && xTaskCreate(uart_task,"scout_wire",3072,NULL,6,NULL)!=pdPASS)
        {scout_link.error=ESP_ERR_NO_MEM;return;}
    if(scout_link.transport==LINK_WIRED) {
        scout_link.ready=true;
        printf("SCOUT link wired on UART1 at %d baud; radio receive-only\n",LINK_UART_BAUD);return;
    }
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
    if(role==LINK_S3 && scout_link.paired && scout_link.ready && scout_link.transport==LINK_WIRELESS) {
        enter_packet(true);
        for(unsigned i=0;i<3;i++){send_message(LINK_FORGET,NULL,0,false);vTaskDelay(pdMS_TO_TICKS(10));}
    }
    nvs_handle_t h;esp_err_t e=nvs_open("scout_link",NVS_READWRITE,&h);
    if(e==ESP_OK){e=nvs_erase_key(h,"peer_v1");if(e==ESP_ERR_NVS_NOT_FOUND)e=ESP_OK;if(e==ESP_OK)e=nvs_commit(h);nvs_close(h);}
    scout_link.error=e;if(e!=ESP_OK)return;
    if(peer_valid(pair.mac) && scout_link.transport==LINK_WIRELESS)(void)esp_now_del_peer(pair.mac);
    if(auth_key){(void)psa_destroy_key(auth_key);auth_key=0;}
    memset(&pair,0,sizeof(pair));scout_link.paired=scout_link.online=scout_link.candidate=scout_link.pairing=false;pending_pair=pending_commit=false;peer_nonce=0;
    (void)key_init();scout_link_pair_window();
}
static void process(const inbox_t *packet,int64_t now,const scout_sweep_t *local,scout_sweep_t *remote) {
    link_message_t m;
    if(!link_decode(packet->data,packet->length,&m) || m.role==role || now-packet->received_at>2000000)return;
    const bool wire=packet->wired;
    if(wire) {
        if(scout_link.transport!=LINK_WIRED) {
            if(role==LINK_C5 && m.type==LINK_HELLO)switch_transport(LINK_WIRED);   /* a wired S3 is on the line */
            return;
        }
        if(m.type==LINK_HELLO){peer_nonce=m.nonce;last_rx=packet->received_at;return;}
        if(m.target!=nonce)return;
    } else {
    if(scout_link.transport==LINK_WIRED)return;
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
    }
    const bool trusted=wire || scout_link.paired;   /* the wire, or an authenticated paired peer */
    if(clock_nonce!=m.nonce){clock_nonce=m.nonce;clock_offset=packet->received_at-(int64_t)m.age_ms*1000;}
    if(m.type==LINK_ACK && role==LINK_S3 && m.length==1) {
        peer_nonce=m.nonce;
        if(pending_pair && save_pair()){scout_link.paired=true;pending_pair=false;scout_link.pairing=false;scout_link.candidate=false;}
        if(scout_link.paired){pending_commit=m.body[0]==0;last_rx=packet->received_at;}
    } else if(m.type==LINK_COMMIT && role==LINK_C5 && (pending_pair || scout_link.paired)) {
        peer_nonce=m.nonce;
        if(pending_pair && save_pair()){scout_link.paired=true;pending_pair=false;}
        if(scout_link.paired){uint8_t done=1;send_message(LINK_ACK,&done,1,false);}
    } else if(m.type==LINK_POLL && role==LINK_C5 && trusted && local && m.length==0) {
        peer_nonce=m.nonce;if(!wire && now-last_rx>150000)scan_until=now+470000;
        last_rx=packet->received_at;scout_link.rssi=packet->rssi;if(!wire)listen_until=now+20000;
        uint8_t body[SCOUT_WIRE_BYTES];scout_encode(local,body);send_message(LINK_SWEEP,body,sizeof(body),false);
#if CONFIG_IDF_TARGET_ESP32C5
        if(now<window_until)ota_status();   /* tells the S3 that BOOT opened the update window */
#endif
    } else if(m.type==LINK_SWEEP && role==LINK_S3 && trusted && remote && m.length==SCOUT_WIRE_BYTES) {
        scout_sweep_t result;
        if(scout_decode(m.body,&result) && result.sequence!=remote->sequence) {*remote=result;scout_link.received++;}
        peer_nonce=m.nonce;last_rx=packet->received_at;scout_link.rssi=packet->rssi;
    } else if(m.type==LINK_REQUEST && role==LINK_C5 && trusted && m.length==10) {
#if CONFIG_IDF_TARGET_ESP32C5
        uint32_t id=scout_get32(m.body);unsigned mhz=m.body[4]|(unsigned)m.body[5]<<8;
        unsigned count=m.body[6]|(unsigned)m.body[7]<<8,rate=m.body[8];
        if(!id || mhz<5362 || mhz>5965 || count<256 || count>16380 || (rate!=1 && rate!=2) || m.body[9])return;
        if(server.id!=id) {
            if(!wire)enter_packet(false);
            const uint32_t *words;int64_t start=esp_timer_get_time();
            bool ok=scout_radio_snapshot(mhz,count,rate,&words);
            server.elapsed=(unsigned)(esp_timer_get_time()-start);server.t0=scout_radio_last_t0;
            server.active=false;server.id=id;server.error=ok?0:1;server.bytes=ok?(count*20+7)/8:0;
            if(ok){link_pack_iq20(words,count,(uint8_t *)0x40820000u);server.crc=scout_crc32((const uint8_t *)0x40820000u,server.bytes);}
            if(!wire)enter_packet(true);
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
    } else if(m.type==LINK_OTA_BEGIN && role==LINK_C5 && trusted && m.length==LINK_OTA_BEGIN_BYTES) {
#if CONFIG_IDF_TARGET_ESP32C5
        peer_nonce=m.nonce;last_rx=packet->received_at;listen_until=now+3000000;ota_begin(m.body,now);
#endif
    } else if(m.type==LINK_OTA_DATA && role==LINK_C5 && trusted && m.length>8 && m.length<=8+LINK_OTA_CHUNK) {
#if CONFIG_IDF_TARGET_ESP32C5
        peer_nonce=m.nonce;last_rx=packet->received_at;listen_until=now+3000000;ota_data(m.body,m.length,now);
#endif
    } else if(m.type==LINK_OTA_STATUS && role==LINK_S3 && trusted && m.length==LINK_OTA_STATUS_BYTES) {
        peer_nonce=m.nonce;last_rx=packet->received_at;
#if !CONFIG_IDF_TARGET_ESP32C5
        if(m.body[10])window_seen_at=now;
#endif
        if(scout_link.ota_state==LINK_OTA_RECEIVING && scout_get32(m.body)==ota.session) {
            ota.acked=true;ota.last=now;ota.retry=0;
            uint32_t next=scout_get32(m.body+4);if(next>ota.next && next<=ota.size)ota.next=next;
            if(m.body[8]==LINK_OTA_FAILED)ota_fail(m.body[9]);
            else if(m.body[8]==LINK_OTA_DONE){ota.next=ota.size;ota_set(LINK_OTA_DONE,LINK_OTA_OK);printf("SCOUT OTA C5 updated\n");}
            else ota_set(LINK_OTA_RECEIVING,LINK_OTA_OK);
        }
    } else if(m.type==LINK_TRANSPORT && role==LINK_C5 && trusted && m.length==1) {
        switch_transport(m.body[0]);
    }
}
#if !CONFIG_IDF_TARGET_ESP32C5
/* Stop-and-wait: one chunk in flight, resent until the C5 reports the next offset. */
static void ota_send(int64_t now) {
    if(now-ota.last>10000000){ota_fail(LINK_OTA_TIMEOUT);return;}
    if(now<ota.retry)return;
    if(!ota.acked || ota.next>=ota.size) {   /* a repeated BEGIN also fetches the final status */
        uint8_t body[LINK_OTA_BEGIN_BYTES]={0};
        scout_put32(body,ota.session);scout_put32(body+4,ota.size);body[8]=ota.flags;memcpy(body+12,ota.sha,32);
        send_message(LINK_OTA_BEGIN,body,sizeof(body),false);ota.retry=now+300000;return;
    }
    uint8_t body[8+LINK_OTA_CHUNK];unsigned bytes=ota.size-ota.next;
    if(bytes>LINK_OTA_CHUNK)bytes=LINK_OTA_CHUNK;
    scout_put32(body,ota.session);scout_put32(body+4,ota.next);memcpy(body+8,ota.image+ota.next,bytes);
    send_message(LINK_OTA_DATA,body,8+bytes,false);ota.retry=now+150000;
}
#endif
bool scout_link_ota_start(bool confirmed) {
#if CONFIG_IDF_TARGET_ESP32C5
    (void)confirmed;return false;
#else
    if(scout_link.ota_state==LINK_OTA_RECEIVING)return false;
    ota.next=ota.size=0;
    if(!scout_link.ready || (!scout_link.paired && scout_link.transport!=LINK_WIRED) || !peer_nonce){ota_set(LINK_OTA_FAILED,LINK_OTA_OFFLINE);return false;}
    static const esp_partition_t *part;static esp_partition_mmap_handle_t map;
    if(!part)part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_ANY,"c5fw");
    if(part && !ota.image) {
        const void *mapped=NULL;
        if(esp_partition_mmap(part,0,part->size,ESP_PARTITION_MMAP_DATA,&mapped,&map)==ESP_OK)ota.image=mapped;
    }
    unsigned size=ota.image?link_esp_image_size(ota.image,part->size,OTA_CHIP_ID):0;size_t hashed=0;
    if(!size || psa_crypto_init()!=PSA_SUCCESS ||
       psa_hash_compute(PSA_ALG_SHA_256,ota.image,size,ota.sha,sizeof(ota.sha),&hashed)!=PSA_SUCCESS || hashed!=32)
        {ota_set(LINK_OTA_FAILED,LINK_OTA_NO_IMAGE);return false;}
    ota.session=esp_random()|1u;ota.size=size;ota.next=0;ota.flags=confirmed?LINK_OTA_CONFIRMED:0;ota.acked=false;
    ota.last=esp_timer_get_time();ota.retry=0;ota_set(LINK_OTA_RECEIVING,LINK_OTA_OK);
    printf("SCOUT OTA sending %u bytes to the C5\n",size);return true;
#endif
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
#if CONFIG_IDF_TARGET_ESP32C5
    if(gpio_get_level(OTA_BOOT_GPIO)==0) {
        if(!boot_down_at)boot_down_at=now;
        else if(now-boot_down_at>=LINK_OTA_HOLD_US && now>=window_until)
            {window_until=now+LINK_OTA_WINDOW_US;printf("SCOUT OTA window open for 60 s\n");}
        /* 10 s: leave wired mode, so a C5 with no wire attached can be reached over the air again. */
        if(now-boot_down_at>=10000000 && scout_link.transport==LINK_WIRED)switch_transport(LINK_WIRELESS);
    } else boot_down_at=0;
    if(scout_link.ota_state==LINK_OTA_RECEIVING && now-ota.last>15000000)ota_fail(LINK_OTA_TIMEOUT);
    if(scout_link.ota_state==LINK_OTA_DONE && now>=ota.restart_at)esp_restart();
#else
    scout_link.c5_window=window_seen_at && now-window_seen_at<2000000;
#endif
    bool ota_busy=scout_link.ota_state==LINK_OTA_RECEIVING || (role==LINK_C5 && scout_link.ota_state==LINK_OTA_DONE);
    if(scout_link.transport==LINK_WIRED) {
        /* UART runs beside the radio, so no packet windows; the radio stays receive-only. */
        inbox_t packet;while(xQueueReceive(inbox,&packet,0))process(&packet,now,local,remote);
        if(now-last_hello>=250000){send_message(LINK_HELLO,NULL,0,true);last_hello=now;}
        for(unsigned i=0;i<64 && server.active;i++)server_step(now);   /* a snapshot goes out in one burst */
#if !CONFIG_IDF_TARGET_ESP32C5
        if(scout_link.ota_state==LINK_OTA_RECEIVING)ota_send(now);
#endif
        if(role==LINK_S3 && peer_nonce && now-last_poll>=100000 && scout_link.ota_state!=LINK_OTA_RECEIVING)
            {send_message(LINK_POLL,NULL,0,false);last_poll=now;}
        scout_link.online=last_rx>0 && now-last_rx<2000000;
        return ota_busy;   /* pauses scanning only while an update is written */
    }
    if(paused && !ota_busy){packet_mode=false;return false;}
    bool window=server.active || now<listen_until || now%500000>=400000;
    if(role==LINK_C5 && !server.active && last_rx && now-last_rx<2000000)window=now<listen_until || now>=scan_until;
    /* Reacquisition occasionally spans an entire peer cycle, avoiding phase lockout. */
    if(role==LINK_C5 && now-last_rx>=2000000 && now%5000000<600000)window=true;
    if(scout_link_hold || ota_busy)window=true;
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
#if !CONFIG_IDF_TARGET_ESP32C5
        if(scout_link.ota_state==LINK_OTA_RECEIVING)ota_send(now);
#endif
        if(role==LINK_S3 && scout_link.paired && peer_nonce && now-last_poll>=20000 && scout_link.ota_state!=LINK_OTA_RECEIVING) {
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
    const bool wired=scout_link.transport==LINK_WIRED;
    if(!scout_link.ready || (!scout_link.paired && !wired) || !scout_link.online || !peer_nonce)return "ERR no C5 link\n";
    if(!out || !elapsed || !capture_t0 || n<256 || n>16380 || mhz<5362 || mhz>5965 || (rate!=1 && rate!=2))return "ERR snapshot args\n";
    bool previous=packet_mode;if(!wired)enter_packet(true);
    memset(&client,0,sizeof(client));client.active=true;client.id=esp_random();if(!client.id)client.id=1;
    client.out=out;client.words=n;uint8_t request[10]={0};scout_put32(request,client.id);
    request[4]=mhz;request[5]=mhz>>8;request[6]=n;request[7]=n>>8;request[8]=rate;
    /* Wired: 921600 baud moves a 41 KB snapshot in about 0.45 s, so allow longer and retry less. */
    int64_t end=esp_timer_get_time()+(wired?2000000:1200000),retry=0;bool interrupted=false;
    do {
        int64_t now=esp_timer_get_time();
        if(now>=retry){send_message(LINK_REQUEST,request,sizeof(request),false);retry=now+(wired?900000:220000);}
        inbox_t message;while(xQueueReceive(inbox,&message,0))process(&message,now,NULL,NULL);
        if(client.complete)break;
        if(scout_display_touch_pending()){interrupted=true;break;}
        vTaskDelay(pdMS_TO_TICKS(1));
    }while(esp_timer_get_time()<end);
    client.active=false;if(!wired)enter_packet(previous);
    if(!client.complete)return interrupted?"ERR C5 snapshot interrupted\n":"ERR C5 snapshot timeout\n";
    if(client.error)return "ERR C5 capture failed\n";
    if(scout_crc32((const uint8_t *)out,client.bytes)!=client.crc)return "ERR C5 snapshot CRC\n";
    link_unpack_iq20(out,n);*elapsed=client.elapsed;*capture_t0=client.t0;return NULL;
#else
    (void)mhz;(void)n;(void)rate;(void)out;(void)elapsed;(void)capture_t0;return "ERR S3 only\n";
#endif
}
