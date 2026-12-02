#include "../espsoup/main/scout_dual/link_wire.h"
#include "../espsoup/main/scout_dual/geiger.h"
#include "../espsoup/main/scout_dual/battery.h"
#include "../espsoup/main/scout_dual/viewport.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    scout_battery_t battery={.millivolts=3700,.sampled=1};
    assert(scout_battery_valid(&battery,1000));assert(!scout_battery_valid(&battery,5000001));
    battery.error=1;assert(!scout_battery_valid(&battery,1000));battery.error=0;
    battery.millivolts=5000;assert(!scout_battery_valid(&battery,1000));
    for(unsigned landscape=0;landscape<2;landscape++)for(int py=-1;py<=280;py++)for(int px=-1;px<=240;px++) {
        int x,y;bool mapped=scout_viewport(landscape,px,py,&x,&y);
        if(mapped)assert(x>=0 && x<(landscape?320:240) && y>=0 && y<(landscape?240:320));
        else assert(px<0 || px>=240 || py<0 || py>=280 || (landscape?px:py)<STATUS_HEIGHT);
    }
    assert(link_same_start(1000,4000) && link_same_start(4000,1000));
    assert(!link_same_start(1000,4001) && !link_same_start(4001,1000));
    uint8_t packet[LINK_MAX_PACKET],payload[LINK_MAX_BODY];memset(payload,77,sizeof(payload));
    unsigned n=link_encode(packet,LINK_SWEEP,LINK_C5,123,456,789,payload,sizeof(payload));
    link_message_t m;assert(n==LINK_MAX_PACKET && link_decode(packet,n,&m));
    assert(m.role==LINK_C5 && m.nonce==123 && m.target==456 && m.length==LINK_MAX_BODY && !memcmp(m.body,payload,sizeof(payload)));
    for(unsigned size=0;size<n;size++)assert(!link_decode(packet,size,&m));
    packet[80]^=1;assert(!link_decode(packet,n,&m));packet[80]^=1;
    packet[6]=2;assert(!link_decode(packet,n,&m));
    assert(!link_encode(packet,LINK_SWEEP,LINK_C5,1,2,3,payload,LINK_MAX_BODY+1));
    static uint32_t samples[16380],copy[16380];static uint8_t packed[40950];
    for(unsigned size=1;size<=16380;size=size<100?size+1:size+257) {
        for(unsigned i=0;i<size;i++)samples[i]=(i*982451653u)^0xaad753dfu;
        memset(packed,0xcc,sizeof(packed));unsigned bytes=link_pack_iq20(samples,size,packed);
        assert(bytes==(size*20+7)/8 && (bytes==sizeof(packed) || packed[bytes]==0xcc));
        memcpy(copy,packed,bytes);link_unpack_iq20(copy,size);
        for(unsigned i=0;i<size;i++)assert(copy[i]==(samples[i]&0xfffffu));
    }
    assert(geiger_rate(0)==0 && geiger_rate(5)==0 && geiger_rate(6)==1 && geiger_rate(36)==30 && geiger_rate(120)==30);
    assert(GEIGER_HIGH_HZ>GEIGER_LOW_HZ);
    geiger_clock_t g={.seen={1,1},.strength={36,36},.enabled=true};unsigned low=0,high=0;
    for(int64_t t=1000;t<1000000;t+=2000){unsigned hz=geiger_step(&g,t);if(hz==GEIGER_LOW_HZ)low++;if(hz==GEIGER_HIGH_HZ)high++;}
    assert(low && high && low<2*high && high<2*low);
    assert(geiger_step(&g,3000000)==0);
    g.enabled=false;assert(geiger_step(&g,3100000)==0);
    g.test_until=4000000;g.test_band=1;g.next[1]=0;assert(geiger_step(&g,3200000)==GEIGER_HIGH_HZ);
    assert(geiger_step(&g,5000000)==0);
    unsigned hashes[GEIGER_PACK_COUNT];
    for(unsigned pack=0;pack<GEIGER_PACK_COUNT;pack++) {
        unsigned hash=2166136261u;
        for(unsigned age=0;age<50000;age+=2000) {
            unsigned lo=geiger_voice(pack,0,age),hi=geiger_voice(pack,1,age);
            assert((!lo && !hi) || (lo>=800 && lo<=1800 && hi>=2800 && hi<=3800));
            hash=(hash^lo)*16777619u;
        }
        hashes[pack]=hash;for(unsigned before=0;before<pack;before++)assert(hashes[before]!=hash);
        geiger_clock_t voice={.pack=pack,.seen={1,1},.strength={36,36},.enabled=true};low=high=0;
        for(int64_t t=1000;t<1000000;t+=2000){unsigned hz=geiger_step(&voice,t);if(hz && hz<2000)low++;if(hz>2000)high++;}
        assert(low && high && low<2*high && high<2*low);
        assert(!geiger_step(&voice,3000000));voice.enabled=false;assert(!geiger_step(&voice,3100000));
    }
    assert(geiger_duration(GEIGER_PACK_COUNT)==6000);
    puts("Pair timing/protocol boundaries and Geiger pitch, fairness, rate, mute, stale-data and test-tone checks passed");
}
