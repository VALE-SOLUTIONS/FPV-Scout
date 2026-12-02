/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#define STATUS_HEIGHT 18
/* A separate status strip preserves every control in the main 240x320 canvas. */
static inline bool scout_viewport(bool landscape,int px,int py,int *x,int *y) {
    if(px<0 || px>=240 || py<0 || py>=280)return false;
    if(landscape) {
        if(px<STATUS_HEIGHT)return false;
        *x=py*320/280;*y=239-(px-STATUS_HEIGHT)*240/(240-STATUS_HEIGHT);
    } else {
        if(py<STATUS_HEIGHT)return false;
        *x=px;*y=(py-STATUS_HEIGHT)*320/(280-STATUS_HEIGHT);
    }
    return true;
}
