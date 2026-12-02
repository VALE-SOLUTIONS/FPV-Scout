/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define BATTERY_BAR_WIDTH 44
/* Draw one row of a 40x14 battery body plus its four-pixel terminal. */
static inline void scout_battery_bar_row(uint16_t *pixels,int width,int y,int x,
    int percent,bool valid,uint16_t outline,uint16_t fill) {
    if(y<5 || y>=19)return;
    int row=y-5;
    bool known=valid && percent>=0 && percent<=100;
    int filled=known?36*percent/100:0;
    for(int col=0;col<BATTERY_BAR_WIDTH;col++) {
        int target=x+col;if(target<0 || target>=width)continue;
        bool edge=col<40 && (row==0 || row==13 || col==0 || col==39);
        bool terminal=col>=40 && row>=4 && row<10;
        if(edge || terminal)pixels[target]=outline;
        else if(known && row>=2 && row<12 && col>=2 && col<2+filled)pixels[target]=fill;
    }
}
