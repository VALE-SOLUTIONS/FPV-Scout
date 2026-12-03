/* C5 update-over-link helpers: image sizing, the physical gate and wire types.
 * Optional argv[1]: a real ESP32-C5 signal_scout.bin, whose parsed size must equal the file size. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../espsoup/main/scout_dual/link_wire.h"

static unsigned make_image(uint8_t *image,unsigned chip,const unsigned *segments,unsigned count,bool hash) {
    memset(image,0,4096);image[0]=0xE9;image[1]=(uint8_t)count;image[12]=(uint8_t)chip;image[13]=(uint8_t)(chip>>8);image[23]=hash;
    unsigned at=24;
    for(unsigned i=0;i<count;i++){scout_put32(image+at+4,segments[i]);at+=8+segments[i];}
    at=(at+16)&~15u;return hash?at+32:at;
}
int main(int argc,char **argv) {
    static uint8_t image[4096];const unsigned segments[]={100,37};
    unsigned size=make_image(image,23,segments,2,true);
    assert(size==224 && link_esp_image_size(image,sizeof(image),23)==224);
    assert(link_esp_image_size(image,size,23)==224);           /* exact fit */
    assert(!link_esp_image_size(image,size-1,23));             /* truncated */
    assert(!link_esp_image_size(image,sizeof(image),9));       /* image for another chip */
    size=make_image(image,23,segments,2,false);assert(size==192 && link_esp_image_size(image,sizeof(image),23)==192);
    const unsigned aligned[]={8};size=make_image(image,23,aligned,1,false);   /* 40 bytes: checksum needs a new 16-byte block */
    assert(size==48 && link_esp_image_size(image,sizeof(image),23)==48);
    make_image(image,23,segments,2,true);image[0]=0;assert(!link_esp_image_size(image,sizeof(image),23));
    make_image(image,23,segments,0,true);assert(!link_esp_image_size(image,sizeof(image),23));
    const unsigned huge[]={0xfffffff0u};make_image(image,23,huge,1,true);assert(!link_esp_image_size(image,sizeof(image),23));

    assert(link_ota_allowed(LINK_OTA_CONFIRMED,100,0));        /* confirmed on the watch */
    assert(link_ota_allowed(0,100,200));                       /* C5 BOOT window open */
    assert(!link_ota_allowed(0,200,200) && !link_ota_allowed(0,100,0));

    uint8_t packet[LINK_MAX_PACKET],body[LINK_OTA_STATUS_BYTES]={1,2,3};link_message_t m;
    unsigned n=link_encode(packet,LINK_OTA_STATUS,LINK_C5,7,9,11,body,sizeof(body));
    assert(n && link_decode(packet,n,&m) && m.type==LINK_OTA_STATUS && m.length==LINK_OTA_STATUS_BYTES);
    packet[4]=LINK_TRANSPORT+1;scout_put32(packet+LINK_HEADER+sizeof(body),scout_crc32(packet,LINK_HEADER+sizeof(body)));
    assert(!link_decode(packet,n,&m));
    assert(8+LINK_OTA_CHUNK<=LINK_MAX_BODY-16);                /* DATA fits beside the HMAC tag */
    assert(!strcmp(link_ota_error_text(LINK_OTA_NO_SLOT),"C5 needs one USB flash first") && !strcmp(link_ota_error_text(99),"Unknown error"));

    /* Wired stream: noise, two back-to-back frames, a corrupted frame, then a good one. */
    static link_stream_t stream;static uint8_t line[3*LINK_MAX_PACKET+64];unsigned at=0,found=0,sizes[4]={0};
    const uint8_t noise[]={0x00,'F','S','C',0xff,'F','S','C','2',0x01};memcpy(line,noise,sizeof(noise));at=sizeof(noise);
    uint8_t big[LINK_RPC_CHUNK+28];for(unsigned i=0;i<sizeof(big);i++)big[i]=(uint8_t)(i*7);
    at+=link_encode(line+at,LINK_CHUNK,LINK_C5,1,2,3,big,sizeof(big));
    at+=link_encode(line+at,LINK_POLL,LINK_S3,4,5,6,NULL,0);
    unsigned bad=at;at+=link_encode(line+at,LINK_SWEEP,LINK_C5,7,8,9,body,sizeof(body));line[bad+LINK_HEADER]^=0x40;   /* CRC now fails */
    at+=link_encode(line+at,LINK_TRANSPORT,LINK_S3,10,11,12,"\x01",1);
    for(unsigned i=0;i<at;i++) {
        unsigned size=link_stream_push(&stream,line[i]);
        if(size){assert(found<4 && link_decode(stream.buf,size,&m));sizes[found++]=m.type;}
    }
    assert(found==3 && sizes[0]==LINK_CHUNK && sizes[1]==LINK_POLL && sizes[2]==LINK_TRANSPORT);
    memset(&stream,0,sizeof(stream));                          /* a header claiming an oversized body is skipped */
    uint8_t fake[LINK_HEADER]={'F','S','C','2'};fake[20]=0xff;fake[21]=0xff;
    for(unsigned i=0;i<sizeof(fake);i++)assert(!link_stream_push(&stream,fake[i]));
    unsigned n2=link_encode(line,LINK_HELLO,LINK_C5,1,0,2,NULL,0);unsigned got=0;
    for(unsigned i=0;i<n2;i++)got|=link_stream_push(&stream,line[i]);
    assert(got==n2);

    if(argc>1) {
        FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long length=ftell(f);fseek(f,0,SEEK_SET);
        uint8_t *real=malloc((size_t)length+4096);assert(real && fread(real,1,(size_t)length,f)==(size_t)length);fclose(f);
        memset(real+length,0xff,4096);   /* erased flash after the image in the c5fw partition */
        assert(link_esp_image_size(real,(unsigned)length+4096,23)==(unsigned)length);
        printf("real image: %ld bytes parsed exactly\n",length);free(real);
    }
    puts("C5 OTA: image sizing, BOOT/confirm gate, wire types and chunk size passed");
}
