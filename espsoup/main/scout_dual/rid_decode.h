/* SPDX-License-Identifier: GPL-3.0-or-later
 * C port of rust-scout/src/remote_id.rs; same strict wire layouts and checks.
 * Only broadcast Basic ID text is decoded, never inferred aircraft identity. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
static inline bool rid_message(const uint8_t *p,size_t n,char id[21]) {
    if(n!=25 || (p[0]&15)>2 || (p[0]>>4)>5) return false;
    if((p[0]>>4)==0) {
        if((p[1]>>4)<1 || (p[1]>>4)>4) return false;
        unsigned length=0;
        while(length<20 && p[2+length]) {if(p[2+length]<32 || p[2+length]>126) return true;length++;}
        if(length && !id[0]) {memcpy(id,p+2,length);id[length]=0;}
    }
    return true;
}
static inline bool rid_pack(const uint8_t *p,size_t n,char id[21]) {
    if(n<3 || (p[0]>>4)!=15 || (p[0]&15)>2 || p[1]!=25 || p[2]<1 || p[2]>9 || n!=3u+p[2]*25u) return false;
    for(unsigned i=0;i<p[2];i++) if(!rid_message(p+3+25*i,25,id)) return false;
    return true;
}
static inline unsigned rid_wifi(const uint8_t *p,size_t n,char result[21]) {
    if(!p || !result || n<24 || n>2304 || (p[1]&0xc7) || (p[22]&15)) return 0;
    char id[21]={0};
    if(p[0]==0x80 && n>=36) {
        for(size_t at=36;at+2<=n;) {
            unsigned tag=p[at],length=p[at+1];at+=2;
            if(length>n-at) return 0;
            if(tag==221 && length>=5 && !memcmp(p+at,"\xfa\x0b\xbc\x0d",4)) {
                if(!rid_pack(p+at+5,length-5,id)) return 0;
                memcpy(result,id,21);return 1;
            }
            at+=length;
        }
    } else if(p[0]==0xd0 && n>=30 && !memcmp(p+24,"\x04\x09\x50\x6f\x9a\x13",6)) {
        for(size_t at=30;at+3<=n;) {
            unsigned tag=p[at],length=p[at+1]|(unsigned)p[at+2]<<8;at+=3;
            if(length>n-at) return 0;
            if(tag==3 && length>=11 && !memcmp(p+at,"\x88\x69\x19\x9d\x92\x09",6) && p[at+8]==0x10) {
                if(p[at+9]!=length-10 || !rid_pack(p+at+11,length-11,id)) return 0;
                memcpy(result,id,21);return 2;
            }
            at+=length;
        }
    }
    return 0;
}
static inline bool rid_ble(const uint8_t *p,size_t n,char result[21]) {
    if(!p || !result || !n || n>1650) return false;
    for(size_t at=0;at<n;) {
        unsigned length=p[at++]; if(length>n-at) return false;
        if(!length) break;
        if(length>=5 && !memcmp(p+at,"\x16\xfa\xff\x0d",4)) {
            char id[21]={0}; const uint8_t *payload=p+at+5;size_t bytes=length-5;
            bool valid=bytes && ((payload[0]>>4)==15?rid_pack(payload,bytes,id):rid_message(payload,bytes,id));
            if(valid) {memcpy(result,id,21);return true;}
        }
        at+=length;
    }
    return false;
}
