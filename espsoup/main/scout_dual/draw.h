/* SPDX-License-Identifier: GPL-3.0-or-later. Shared device/host pixel renderer. */
#pragma once
#include "cyd_font_smooth_data.h"
static int scout_canvas_w=240,scout_canvas_h=320;
#define WIDTH scout_canvas_w
#define HEIGHT scout_canvas_h
#define SCOUT_CANVAS_PIXELS (240*320)
static uint16_t *pixels;
static uint16_t rgb(unsigned r,unsigned g,unsigned b) {
    unsigned c=((r>>3)<<11)|((g>>2)<<5)|(b>>3);return (uint16_t)((c>>8)|(c<<8));
}
static void rectangle(int x,int y,int w,int h,uint16_t color) {
    for(int yy=y;yy<y+h && yy<HEIGHT;yy++)for(int xx=x;xx<x+w && xx<WIDTH;xx++)
        if(xx>=0 && yy>=0)pixels[yy*WIDTH+xx]=color;
}
static void box(int x,int y,int w,int h,uint16_t color) {
    for(int row=0;row<h;row++) {
        int edge=row<6?6-row:row>=h-6?row-(h-7):0;
        if(edge>4)edge=4;
        rectangle(x+edge,y+row,w-2*edge,1,color);
    }
}
static int label_width(const char *text,unsigned font) {
    int width=0;const cyd_smooth_font_t *f=&cyd_smooth_fonts[font];
    for(;*text;text++){unsigned c=(unsigned char)*text;width+=f->glyphs[(c>=32 && c<=126?c:'?')-32].advance;}
    return width;
}
static void label(int x,int y,const char *text,uint16_t fg,unsigned font) {
    const cyd_smooth_font_t *f=&cyd_smooth_fonts[font];
    for(;*text;text++) {
        unsigned c=(unsigned char)*text;const cyd_glyph_t *g=&f->glyphs[(c>=32 && c<=126?c:'?')-32];
        for(unsigned row=0;row<g->h;row++)for(unsigned col=0;col<g->w;col++) {
            int xx=x+g->left+col,yy=y+g->top+row;if(xx<0 || xx>=WIDTH || yy<0 || yy>=HEIGHT)continue;
            unsigned index=row*g->w+col,packed=f->pixels[g->offset+index/2];
            unsigned a=index&1?packed&15:packed>>4;if(!a)continue;
            unsigned bg=pixels[yy*WIDTH+xx];bg=(bg>>8)|((bg&255)<<8);
            unsigned fgc=(fg>>8)|((fg&255)<<8);
            unsigned r=(((fgc>>11)*a+(bg>>11)*(15-a)+7)/15);
            unsigned green=((((fgc>>5)&63)*a+((bg>>5)&63)*(15-a)+7)/15);
            unsigned b=(((fgc&31)*a+(bg&31)*(15-a)+7)/15);
            unsigned value=(r<<11)|(green<<5)|b;pixels[yy*WIDTH+xx]=(value>>8)|(value<<8);
        }
        x+=g->advance;
    }
}
static void centered(int center,int y,const char *text,uint16_t color,unsigned font) {
    label(center-label_width(text,font)/2,y,text,color,font);
}
