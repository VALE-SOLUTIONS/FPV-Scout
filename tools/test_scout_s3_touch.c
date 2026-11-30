#include "../espsoup/main/scout_dual/touch_input.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    assert(scout_gesture_direction(5,-5)==SCOUT_GESTURE_TAP);
    assert(scout_gesture_direction(20,0)==SCOUT_GESTURE_NONE);
    assert(scout_gesture_direction(80,10)==SCOUT_GESTURE_RIGHT);
    assert(scout_gesture_direction(-80,10)==SCOUT_GESTURE_LEFT);
    assert(scout_gesture_direction(10,-80)==SCOUT_GESTURE_UP);
    assert(scout_gesture_direction(10,80)==SCOUT_GESTURE_DOWN);
    assert(scout_gesture_direction(50,50)==SCOUT_GESTURE_NONE);
    for(unsigned color=0;color<=65535;color+=31) {
        assert(scout_touch_tint((uint16_t)color,0x1234,0)==color);
        assert(scout_touch_tint((uint16_t)color,0x1234,256)==0x1234);
        assert(scout_touch_tint((uint16_t)color,0x1234,999)==0x1234);
    }
    assert(scout_touch_tint(0,0xffff,128)!=0 && scout_touch_tint(0,0xffff,128)!=0xffff);
    assert(scout_gesture_direction(35,0)==SCOUT_GESTURE_NONE);
    assert(scout_gesture_direction(36,24)==SCOUT_GESTURE_RIGHT);
    assert(scout_gesture_direction(36,25)==SCOUT_GESTURE_NONE);
    scout_contact_t contact={0};scout_touch_event_t event;
    assert(!scout_contact_sample(&contact,true,40,100,1000,&event));
    assert(!scout_contact_sample(&contact,true,48,100,9000,&event));
    assert(!scout_contact_sample(&contact,true,120,100,17000,&event));
    for(int64_t t=25000;t<49000;t+=8000)assert(!scout_contact_sample(&contact,false,0,0,t,&event));
    assert(scout_contact_sample(&contact,false,0,0,49000,&event));
    assert(event.kind==SCOUT_GESTURE_RIGHT && event.x==40 && event.end_x==120);
    assert(!scout_contact_sample(&contact,false,0,0,57000,&event));
    assert(!scout_contact_sample(&contact,true,100,100,200000,&event));
    assert(!scout_contact_sample(&contact,true,101,102,208000,&event));
    assert(!scout_contact_sample(&contact,false,0,0,216000,&event));
    assert(scout_contact_sample(&contact,false,0,0,240000,&event));
    assert(event.kind==SCOUT_GESTURE_TAP);
    scout_touch_filter_t s={0};
    assert(!scout_touch_sample(&s,true,45,92,1000));
    assert(scout_touch_sample(&s,true,47,94,9000));
    assert(s.x==45 && s.y==92); /* First contact stays latched while RF is busy. */
    for(int64_t t=17000;t<1000000;t+=8000)assert(!scout_touch_sample(&s,true,48,94,t));
    assert(!scout_touch_sample(&s,false,0,0,1000000));
    assert(!scout_touch_sample(&s,true,50,95,1008000)); /* Release chatter. */
    assert(s.held);
    for(int64_t t=1016000;t<=1048000;t+=8000)assert(!scout_touch_sample(&s,false,0,0,t));
    assert(!s.held);
    assert(!scout_touch_sample(&s,true,160,210,1056000));
    assert(scout_touch_sample(&s,true,161,211,1064000));
    assert(s.x==160 && s.y==210);
    scout_touch_filter_t short_noise={0};
    assert(!scout_touch_sample(&short_noise,true,1,1,1000));
    assert(!scout_touch_sample(&short_noise,false,0,0,5000));
    assert(!short_noise.held);
    scout_touch_filter_t taps={0};unsigned accepted=0;
    for(int64_t t=1000;t<1000001;t+=8000) {
        /* 24ms taps, 40ms apart: suppress rapid duplicate actions. */
        bool down=(t%40000)<24000;
        accepted+=scout_touch_sample(&taps,down,100,100,t);
    }
    assert(accepted<10 && accepted>0);
    puts("Touch: release-only taps/swipes, no pre-swipe tap, tint blending, first-point stability, held contact and chatter suppression passed");
}
