/* SPDX-License-Identifier: GPL-3.0-or-later
 * Shared SignalScout main home renderer. Drawing primitives are supplied by the board. */
#pragma once
static void scout_home_render(const char *version,const char *phase,const char *const results[4]) {
    const bool landscape = cyd_landscape();
    const int width = cyd_width(), height = cyd_height();
    const uint16_t bg = CYD_RGB(10,14,20), button = CYD_RGB(27,38,54), card = CYD_RGB(17,24,35);
    const uint16_t white = CYD_RGB(238,243,250), muted = CYD_RGB(145,161,182), teal = CYD_RGB(64,218,190);
    const char *const names[] = {"Analog Video", "Digital Video", "Control Links", "Remote ID"};
    const scout_bg_label_t heading[] = {
        {16,9,"SignalScout",white,CYD_FONT_TITLE},
        {width-16-cyd_label_width(version,CYD_FONT_SMALL),14,version,muted,CYD_FONT_SMALL},
        {16,35,phase,muted,CYD_FONT_SMALL},
    };
    const bool buffered = cyd_frame_begin();
    scout_background(0,height,bg,heading,sizeof(heading)/sizeof(heading[0]));
    for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); ++i) {
        const int y = SCOUT_ALL_ROW_Y + (int)i * SCOUT_ALL_ROW_PITCH(landscape);
        const bool detected = results[i][0] != '\0';
        const scout_bg_label_t labels[] = {
            {28,y+2,names[i],white,CYD_FONT_UI},
            {28,y+(landscape ? 17 : 23),detected ? results[i] : "No recent detection",detected ? teal : muted,CYD_FONT_SMALL},
            {width-38,y+(landscape ? 7 : 13),">",white,CYD_FONT_UI},
        };
        scout_pill(16,y,width-32,SCOUT_ALL_ROW_H(landscape),card,labels,sizeof(labels)/sizeof(labels[0]));
    }
#ifdef SCOUT_S3_PORT
    const char *const tools[] = {"Spectrum", "Settings", "Signal Log", "Sound"};
#else
    const char *const tools[] = {"Spectrum", "Settings", "Signal Log", "Composite"};
#endif
    const int w = width / 2 - 22, h = SCOUT_MENU_TOOL_H(landscape);
    for (unsigned i = 0; i < sizeof(tools)/sizeof(tools[0]); ++i) {
        const int x = i % 2 ? width / 2 + 6 : 16;
        const int y = SCOUT_MENU_TOOL_Y(landscape) + (int)(i / 2) * SCOUT_MENU_TOOL_PITCH(landscape);
        scout_round(x,y,w,h,6,button);
        const int text_x = x + (w-cyd_label_width(tools[i],CYD_FONT_SMALL))/2;
        cyd_label(text_x,y+(h-12)/2,tools[i],white,button,CYD_FONT_SMALL);
    }
    if (buffered) cyd_frame_end(0,0);
}
