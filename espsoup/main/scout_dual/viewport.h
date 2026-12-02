/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#if CONFIG_SCOUT_BOARD_AMOLED206
#define PANEL_W 410
#define PANEL_H 502
#define STATUS_HEIGHT 24
#else
#define PANEL_W 240
#define PANEL_H 280
#define STATUS_HEIGHT 18
#endif
/* A separate status strip preserves every control in the main 240x320 canvas. */
static inline bool scout_viewport(bool landscape,int px,int py,int *x,int *y) {
    if(px<0 || px>=PANEL_W || py<0 || py>=PANEL_H)return false;
    if(landscape) {
        if(px<STATUS_HEIGHT)return false;
        *x=py*320/PANEL_H;*y=239-(px-STATUS_HEIGHT)*240/(PANEL_W-STATUS_HEIGHT);
    } else {
        if(py<STATUS_HEIGHT)return false;
        *x=px*240/PANEL_W;*y=(py-STATUS_HEIGHT)*320/(PANEL_H-STATUS_HEIGHT);
    }
    return true;
}
