/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include "../espsoup/main/scout_dual/battery_bar.h"
int main(void) {
    enum {W=64};uint16_t guarded[W+2];
    for(int percent=0;percent<=100;percent++) {
        unsigned filled=0;
        for(int y=0;y<24;y++) {
            for(unsigned i=0;i<W+2;i++)guarded[i]=0;
            guarded[0]=guarded[W+1]=0xbeef;
            scout_battery_bar_row(guarded+1,W,y,12,percent,true,1,2);
            assert(guarded[0]==0xbeef && guarded[W+1]==0xbeef);
            for(unsigned i=1;i<=W;i++)if(guarded[i]==2)filled++;
        }
        assert(filled==(unsigned)(36*percent/100)*10);
    }
    for(int x=-10;x<75;x++)for(int y=-1;y<25;y++) {
        for(unsigned i=0;i<W+2;i++)guarded[i]=0;
        guarded[0]=guarded[W+1]=0xbeef;
        scout_battery_bar_row(guarded+1,W,y,x,-1,false,1,2);
        assert(guarded[0]==0xbeef && guarded[W+1]==0xbeef);
        for(unsigned i=1;i<=W;i++)assert(guarded[i]!=2);
    }
    for(unsigned i=0;i<W+2;i++)guarded[i]=0;
    scout_battery_bar_row(guarded+1,W,10,12,101,true,1,2);
    for(unsigned i=1;i<=W;i++)assert(guarded[i]!=2);
    puts("PASS: battery fill 0-100%, unavailable gauge, invalid percentage and clipped draw bounds");
}
