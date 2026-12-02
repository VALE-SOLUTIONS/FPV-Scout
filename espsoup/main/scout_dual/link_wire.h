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
enum {LINK_HELLO=1,LINK_PAIR,LINK_ACK,LINK_COMMIT,LINK_POLL,LINK_SWEEP,LINK_REQUEST,LINK_CHUNK,LINK_FORGET};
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
    if(p[4]<LINK_HELLO || p[4]>LINK_FORGET || p[5]<LINK_S3 || p[5]>LINK_C5)return false;
    *m=(link_message_t){p[4],p[5],scout_get32(p+8),scout_get32(p+12),scout_get32(p+16),(uint16_t)n,p+LINK_HEADER};
    return true;
}
static inline bool link_same_start(uint32_t local_ms,uint32_t peer_ms) {
    uint32_t difference=local_ms>peer_ms?local_ms-peer_ms:peer_ms-local_ms;
    return difference<=3000;
}
