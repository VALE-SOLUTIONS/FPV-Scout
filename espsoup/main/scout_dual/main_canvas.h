/* SPDX-License-Identifier: GPL-3.0-or-later
 * The same Inter renderer and rounded view primitives as SignalScout main. */
#pragma once
#include "cyd_c5.h"
#ifdef ESP_PLATFORM
#include "nvs.h"
#endif
#include "../families/c5_c6_c61/scout_layout.h"
static uint16_t main_band[CYD_MAX_W*CYD_BAND_LINES];
int cyd_width(void){return WIDTH;}
int cyd_height(void){return HEIGHT;}
bool cyd_landscape(void){return WIDTH>HEIGHT;}
void cyd_set_landscape(bool landscape){
    scout_canvas_w=landscape?320:240;scout_canvas_h=landscape?240:320;
#ifdef ESP_PLATFORM
    nvs_handle_t h;if(nvs_open("cyd",NVS_READWRITE,&h)==ESP_OK){esp_err_t error=nvs_set_u8(h,"landscape",landscape?1:0);if(error==ESP_OK)error=nvs_commit(h);nvs_close(h);if(error!=ESP_OK)printf("SCOUT orientation save error=%d\n",error);}
#endif
}
void cyd_fill(int x,int y,int w,int h,uint16_t color){rectangle(x,y,w,h,color);}
void cyd_hline(int x,int y,int w,uint16_t color){rectangle(x,y,w,1,color);}
void cyd_blit(int x,int y,int w,int h,const uint16_t *data) {
    for(int row=0;row<h;row++)for(int col=0;col<w;col++)
        if(x+col>=0 && x+col<WIDTH && y+row>=0 && y+row<HEIGHT)pixels[(y+row)*WIDTH+x+col]=data[row*w+col];
}
uint16_t *cyd_band(void){return main_band;}
bool cyd_frame_begin(void){return true;}
void cyd_frame_end(int from,int to){(void)from;(void)to;}
#include "../../components/cyd_c5/cyd_font_smooth.c"
static int scout_corner_inset(int radius,int row) {
    int inset=radius;
    while(inset>0 && (radius-inset)*(radius-inset)+(radius-row-1)*(radius-row-1)<=radius*radius)inset--;
    return inset+1;
}
static void scout_round(int x,int y,int w,int h,int radius,uint16_t color) {
    cyd_fill(x,y+radius,w,h-2*radius,color);
    for(int row=0;row<radius;row++) {
        int inset=scout_corner_inset(radius,row);
        cyd_hline(x+inset,y+row,w-2*inset,color);cyd_hline(x+inset,y+h-row-1,w-2*inset,color);
    }
}
static inline void scout_center(int x,int y,int width,const char *text,uint16_t fg,uint16_t bg) {
    cyd_label(x+(width-cyd_label_width(text,CYD_FONT_UI))/2,y,text,fg,bg,CYD_FONT_UI);
}
typedef struct {int x,y;const char *text;uint16_t color;cyd_font_t font;} scout_bg_label_t;
static void scout_background(int from,int to,uint16_t bg,const scout_bg_label_t *labels,size_t count) {
    if(from<0)from=0;
    if(to>HEIGHT)to=HEIGHT;
    for(int y=from;y<to;y++) {
        uint16_t *row=pixels+y*WIDTH;for(int x=0;x<WIDTH;x++)row[x]=bg;
        for(size_t i=0;i<count;i++)cyd_label_overlay_row(row,0,y,WIDTH,labels[i].x,labels[i].y,labels[i].text,labels[i].color,labels[i].font);
    }
}
static void scout_pill(int x,int y,int w,int h,uint16_t color,const scout_bg_label_t *labels,size_t count) {
    for(int r=0;r<h;r++) {
        int edge=r<h-1-r?r:h-1-r,inset=edge<8?scout_corner_inset(8,edge):0;
        int span=w-2*inset;
        for(int i=0;i<span;i++)main_band[i]=color;
        for(size_t i=0;i<count;i++)cyd_label_overlay_row(main_band,x+inset,y+r,span,labels[i].x,labels[i].y,labels[i].text,labels[i].color,labels[i].font);
        cyd_blit(x+inset,y+r,span,1,main_band);
    }
}
#include "../families/c5_c6_c61/scout_home_view.h"
