/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#if CONFIG_SCOUT_BOARD_AMOLED206
#define PANEL_W 410
#define PANEL_H 502
#define PANEL_PADDING 24
#define STATUS_HEIGHT 24
#else
#define PANEL_W 240
#define PANEL_H 280
#define PANEL_PADDING 0
#define STATUS_HEIGHT 18
#endif
#define VIEW_W (PANEL_W-2*PANEL_PADDING)
#define VIEW_H (PANEL_H-2*PANEL_PADDING)
static inline bool scout_panel_inside(int px,int py) {
    return px>=PANEL_PADDING && px<PANEL_W-PANEL_PADDING &&
           py>=PANEL_PADDING && py<PANEL_H-PANEL_PADDING;
}
/* A separate status strip preserves every control in the main 240x320 canvas. */
static inline bool scout_viewport(bool landscape,int px,int py,int *x,int *y) {
    if(!scout_panel_inside(px,py))return false;
    px-=PANEL_PADDING;py-=PANEL_PADDING;
    if(landscape) {
        if(px<STATUS_HEIGHT)return false;
        *x=py*320/VIEW_H;*y=239-(px-STATUS_HEIGHT)*240/(VIEW_W-STATUS_HEIGHT);
    } else {
        if(py<STATUS_HEIGHT)return false;
        *x=px*240/VIEW_W;*y=(py-STATUS_HEIGHT)*320/(VIEW_H-STATUS_HEIGHT);
    }
    return true;
}
