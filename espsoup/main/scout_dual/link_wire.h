/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "wire.h"
#define LINK_MAX_BODY 1408
#define LINK_HEADER 24
#define LINK_MAX_PACKET (LINK_HEADER+LINK_MAX_BODY+4)
#define LINK_RPC_CHUNK 1364u
static inline unsigned link_pack_iq20(const uint32_t *samples,unsigned n,uint8_t *out) {
    for(unsigned j=0;j<n;j+=2,out+=5) {
        uint32_t a=samples[j]&0xfffffu,b=j+1<n?samples[j+1]&0xfffffu:0;
        out[0]=a;out[1]=a>>8;out[2]=(a>>16)|(b<<4);
        if(j+1<n){out[3]=b>>4;out[4]=b>>12;}
    }
    return (n*20+7)/8;
}
static inline void link_unpack_iq20(uint32_t *samples,unsigned n) {
    uint8_t *bytes=(uint8_t *)samples;
    for(unsigned end=n;end;end--) {
        unsigned j=end-1,bit=j*20,at=bit/8;
        uint32_t value=bytes[at]|(uint32_t)bytes[at+1]<<8|(uint32_t)bytes[at+2]<<16;
        samples[j]=(value>>(bit&7))&0xfffffu;
    }
}
enum {LINK_S3=1,LINK_C5=2};
enum {LINK_HELLO=1,LINK_PAIR,LINK_ACK,LINK_COMMIT,LINK_POLL,LINK_SWEEP,LINK_REQUEST,LINK_CHUNK,LINK_FORGET,
      LINK_OTA_BEGIN,LINK_OTA_DATA,LINK_OTA_STATUS,LINK_TRANSPORT};
/* Wired (default) carries every message over UART1 and keeps both radios receive-only.
 * Wireless uses the paired ESP-NOW link. LINK_TRANSPORT (S3 to C5, 1 byte) switches the C5. */
enum {LINK_WIRED=0,LINK_WIRELESS=1};
#define LINK_UART_BAUD 921600
/* C5 firmware update over the paired link. BEGIN: session, size, flags, SHA-256 of the image.
 * DATA: session, offset, bytes. STATUS: session, next offset, state, error, C5 update window. */
#define LINK_OTA_CHUNK 1360u
#define LINK_OTA_BEGIN_BYTES 44u
#define LINK_OTA_STATUS_BYTES 12u
#define LINK_OTA_CONFIRMED 1u          /* the user confirmed "Update C5" on the watch */
#define LINK_OTA_WINDOW_US 60000000    /* BOOT held on the C5 opens updates for 60 s */
#define LINK_OTA_HOLD_US 3000000
enum {LINK_OTA_IDLE,LINK_OTA_RECEIVING,LINK_OTA_DONE,LINK_OTA_FAILED};
enum {LINK_OTA_OK,LINK_OTA_DENIED,LINK_OTA_NO_SLOT,LINK_OTA_TOO_BIG,LINK_OTA_FLASH,LINK_OTA_HASH,LINK_OTA_IMAGE,
      LINK_OTA_NO_IMAGE,LINK_OTA_OFFLINE,LINK_OTA_TIMEOUT};
static inline const char *link_ota_error_text(unsigned error) {
    static const char *const text[]={"OK","C5 refused: hold its BOOT 3 s","C5 needs one USB flash first",
        "Image too large for C5","C5 flash write failed","Image hash mismatch","C5 rejected the image",
        "No C5 image on this device","C5 not connected","C5 stopped responding"};
    return error<sizeof(text)/sizeof(text[0])?text[error]:"Unknown error";
}
/* Physical gate: the watch user confirmed, or the C5's own BOOT window is open. */
static inline bool link_ota_allowed(unsigned flags,int64_t now,int64_t window_until) {
    return (flags&LINK_OTA_CONFIRMED) || now<window_until;
}
/* Length of an ESP-IDF app image (header, segments, checksum padding, appended SHA-256), 0 if malformed. */
static inline unsigned link_esp_image_size(const uint8_t *image,unsigned available,unsigned chip_id) {
    if(available<24 || image[0]!=0xE9 || !image[1] || image[1]>16 || (image[12]|(unsigned)image[13]<<8)!=chip_id)return 0;
    unsigned at=24;
    for(unsigned segment=0;segment<image[1];segment++) {
        if(at+8>available)return 0;
        unsigned length=scout_get32(image+at+4);
        if(length>available || at+8+length>available)return 0;
        at+=8+length;
    }
    at=(at+16)&~15u;                   /* checksum byte, then pad to 16 */
    if(image[23])at+=32;               /* hash_appended */
    return at<=available?at:0;
}
enum {LINK_CONFIRM=0,LINK_AUTO=1};
typedef struct {
    uint8_t type,role;
    uint32_t nonce,target,age_ms;
    uint16_t length;
    const uint8_t *body;
} link_message_t;
static inline unsigned link_encode(uint8_t *out,uint8_t type,uint8_t role,uint32_t nonce,uint32_t target,
                                   uint32_t age,const void *body,unsigned length) {
    if(length>LINK_MAX_BODY || (length && !body))return 0;
    memset(out,0,LINK_HEADER);memcpy(out,"FSC2",4);out[4]=type;out[5]=role;out[6]=1;
    scout_put32(out+8,nonce);scout_put32(out+12,target);scout_put32(out+16,age);
    out[20]=length;out[21]=length>>8;
    if(length)memcpy(out+LINK_HEADER,body,length);
    scout_put32(out+LINK_HEADER+length,scout_crc32(out,LINK_HEADER+length));
    return LINK_HEADER+length+4;
}
static inline bool link_decode(const uint8_t *p,unsigned length,link_message_t *m) {
    if(!p || length<LINK_HEADER+4 || memcmp(p,"FSC2",4) || p[6]!=1 || p[7] || p[22] || p[23])return false;
    unsigned n=p[20]|(unsigned)p[21]<<8;
    if(n>LINK_MAX_BODY || length!=LINK_HEADER+n+4 || scout_get32(p+LINK_HEADER+n)!=scout_crc32(p,LINK_HEADER+n))return false;
    if(p[4]<LINK_HELLO || p[4]>LINK_TRANSPORT || p[5]<LINK_S3 || p[5]>LINK_C5)return false;
    *m=(link_message_t){p[4],p[5],scout_get32(p+8),scout_get32(p+12),scout_get32(p+16),(uint16_t)n,p+LINK_HEADER};
    return true;
}
/* UART byte stream to frames. Push one byte at a time; returns the frame length once buf holds
 * a complete CRC-valid frame (copy it out before the next push), else 0. Noise is skipped. */
typedef struct { uint8_t buf[LINK_MAX_PACKET]; unsigned used; } link_stream_t;
static inline unsigned link_stream_push(link_stream_t *s,uint8_t byte) {
    if(s->used>=LINK_MAX_PACKET)s->used=0;
    s->buf[s->used++]=byte;
    for(;;) {
        unsigned prefix=s->used<4?s->used:4,total;link_message_t m;
        if(!memcmp(s->buf,"FSC2",prefix)) {
            if(s->used<LINK_HEADER)return 0;
            unsigned n=s->buf[20]|(unsigned)s->buf[21]<<8;total=LINK_HEADER+n+4;
            if(n<=LINK_MAX_BODY) {
                if(s->used<total)return 0;
                if(link_decode(s->buf,total,&m)){s->used=0;return total;}
            }
        }
        memmove(s->buf,s->buf+1,--s->used);   /* not a frame start: drop one byte and rescan */
        if(!s->used)return 0;
    }
}
static inline bool link_same_start(uint32_t local_ms,uint32_t peer_ms) {
    uint32_t difference=local_ms>peer_ms?local_ms-peer_ms:peer_ms-local_ms;
    return difference<=3000;
}
