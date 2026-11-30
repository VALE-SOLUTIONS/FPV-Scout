/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    int64_t press_at,release_at,next_press;
    int x,y;
    bool held;
} scout_touch_filter_t;
enum {SCOUT_GESTURE_NONE,SCOUT_GESTURE_TAP,SCOUT_GESTURE_RIGHT,SCOUT_GESTURE_LEFT,SCOUT_GESTURE_UP,SCOUT_GESTURE_DOWN};
static inline unsigned scout_gesture_direction(int dx,int dy) {
    int ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
    if(ax<12 && ay<12)return SCOUT_GESTURE_TAP;
    if(ax>=36 && ax*2>=ay*3)return dx>0?SCOUT_GESTURE_RIGHT:SCOUT_GESTURE_LEFT;
    if(ay>=36 && ay*2>=ax*3)return dy>0?SCOUT_GESTURE_DOWN:SCOUT_GESTURE_UP;
    return SCOUT_GESTURE_NONE;
}
static inline uint16_t scout_touch_tint(uint16_t wire,uint16_t tint,unsigned alpha) {
    if(alpha>256)alpha=256;
    unsigned a=(uint16_t)((wire<<8)|(wire>>8)),b=(uint16_t)((tint<<8)|(tint>>8));
    unsigned r=(((a>>11)*(256-alpha)+(b>>11)*alpha)>>8);
    unsigned g=((((a>>5)&63)*(256-alpha)+((b>>5)&63)*alpha)>>8);
    unsigned bl=(((a&31)*(256-alpha)+(b&31)*alpha)>>8);
    uint16_t result=(r<<11)|(g<<5)|bl;return (uint16_t)((result<<8)|(result>>8));
}
/* Capture short taps once; tolerate release chatter without repeating actions. */
static inline bool scout_touch_sample(scout_touch_filter_t *s,bool down,int x,int y,int64_t now) {
    if(down) {
        s->release_at=0;
        if(s->held)return false;
        if(!s->press_at){s->press_at=now;s->x=x;s->y=y;}
        if(now-s->press_at<6000 || now<s->next_press)return false;
        s->held=true;s->next_press=now+140000;return true;
    }
    s->press_at=0;
    if(s->held) {
        if(!s->release_at)s->release_at=now;
        if(now-s->release_at>=24000)s->held=false;
    }
    return false;
}
typedef struct {int x,y,end_x,end_y;unsigned kind;int64_t at;} scout_touch_event_t;
typedef struct {scout_touch_filter_t press;bool tracking;int end_x,end_y;} scout_contact_t;
static inline bool scout_contact_sample(scout_contact_t *s,bool down,int x,int y,int64_t now,scout_touch_event_t *event) {
    if(scout_touch_sample(&s->press,down,x,y,now))s->tracking=true;
    if(down){s->end_x=x;s->end_y=y;}
    if(!s->tracking || s->press.held)return false;
    s->tracking=false;
    unsigned kind=scout_gesture_direction(s->end_x-s->press.x,s->end_y-s->press.y);
    if(kind==SCOUT_GESTURE_NONE)return false;
    *event=(scout_touch_event_t){s->press.x,s->press.y,s->end_x,s->end_y,kind,now};return true;
}
