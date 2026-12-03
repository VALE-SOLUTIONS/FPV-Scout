/* Host test: cc -std=c11 -Wall -Wextra -Werror tools/test_scout_dual.c -o test-dual */
#include "../espsoup/main/scout_dual/wire.h"
#include <assert.h>
#include <stdio.h>

static unsigned feed(scout_parser_t *p, const uint8_t *bytes, unsigned n, scout_sweep_t *out) {
    unsigned frames=0;
    for(unsigned i=0;i<n;i++) { frames+=scout_parse(p,bytes[i],out); assert(p->used<SCOUT_WIRE_BYTES); }
    return frames;
}
int main(void) {
    assert(scout_crc32((const uint8_t *)"123456789",9)==0xcbf43926);
    scout_sweep_t source={.sequence=0xfffffffeu,.sweep_us=54321,.errors=7,.low=5362,.high=5945}, out={0};
    memset(source.level,SCOUT_MISSING,sizeof(source.level)); source.level[0]=-120; source.level[119]=-12;
    uint8_t packet[SCOUT_WIRE_BYTES]; scout_encode(&source,packet);
    assert(scout_decode(packet,&out));
    assert(out.sequence==source.sequence && out.sweep_us==54321 && out.errors==7);
    assert(out.low==5362 && out.high==5945 && !memcmp(out.level,source.level,SCOUT_BINS));
    assert(scout_peak(&out)==119);
    memset(out.level,SCOUT_MISSING,sizeof(out.level)); assert(scout_peak(&out)==-1);
    scout_parser_t parser={0};
    assert(feed(&parser,(const uint8_t *)"noiseS5S5Cno",12,&out)==0);
    assert(feed(&parser,packet,17,&out)==0);
    assert(feed(&parser,packet+17,SCOUT_WIRE_BYTES-17,&out)==1);
    /* A truncated frame, arbitrary junk, then a good frame must resynchronize. */
    assert(feed(&parser,packet,70,&out)==0);
    assert(feed(&parser,(const uint8_t *)"bad",3,&out)==0);
    assert(feed(&parser,packet,SCOUT_WIRE_BYTES,&out)==1);
    uint8_t bad[SCOUT_WIRE_BYTES]; memcpy(bad,packet,sizeof(bad)); bad[45]^=1;
    assert(feed(&parser,bad,sizeof(bad),&out)==0);
    assert(feed(&parser,packet,sizeof(packet),&out)==1);
    bad[20]=1; scout_put32(bad+140,scout_crc32(bad,140)); assert(!scout_decode(bad,&out));
    memcpy(bad,packet,sizeof(bad)); bad[16]^=1; scout_put32(bad+140,scout_crc32(bad,140));
    assert(!scout_decode(bad,&out));
    /* Missing / stale readings must never appear live. */
    assert(!scout_remote_live(100,0)); assert(scout_remote_live(2000000,1));
    assert(!scout_remote_live(2000001,1)); assert(!scout_remote_live(5,6));
    for(unsigned khz=5362000;khz<=5945000;khz++) assert(scout_bin(khz,5362,5945)<SCOUT_BINS);
    assert(scout_bin(5362000,5362,5945)==0); assert(scout_bin(5945000,5362,5945)==119);
    /* Deterministic garbage plus periodic intact packets: bounds and recovery. */
    uint32_t rng=1;
    for(unsigned i=0;i<50000;i++) {
        rng=rng*1664525u+1013904223u; (void)scout_parse(&parser,(uint8_t)(rng>>24),&out);
        assert(parser.used<SCOUT_WIRE_BYTES);
        if(i%997==0) assert(feed(&parser,packet,sizeof(packet),&out)==1);
    }
    puts("SignalScout S3-C5 protocol, resync, ranges, missing data and timeout checks passed");
}
