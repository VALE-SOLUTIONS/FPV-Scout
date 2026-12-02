/* Compile with -I espsoup/components/cyd_c5. Optional argv[1] writes PPM previews. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../espsoup/main/scout_dual/ui_state.h"
#include "../espsoup/main/scout_dual/draw.h"
#include "../espsoup/main/scout_dual/ui_render.h"
feature_state_t scout_features;
scout_link_state_t scout_link;
bool scout_audio_enabled=true;
unsigned scout_audio_pack;
int scout_audio_error;
static uint16_t guarded[SCOUT_CANVAS_PIXELS+2];
static void image(const char *root,unsigned page) {
    if(!root)return;
    char path[512];snprintf(path,sizeof(path),"%s/page-%u.ppm",root,page);
    FILE *f=fopen(path,"wb");assert(f);fprintf(f,"P6\n%d %d\n255\n",WIDTH,HEIGHT);
    for(unsigned i=0;i<(unsigned)(WIDTH*HEIGHT);i++) {
        unsigned c=pixels[i];c=(c>>8)|((c&255)<<8);
        unsigned char rgb8[]={((c>>11)&31)*255/31,((c>>5)&63)*255/63,(c&31)*255/31};
        assert(fwrite(rgb8,3,1,f)==1);
    }
    assert(!fclose(f));
}
int main(int argc,char **argv) {
    ui_init(&ui);assert(ui_preferences_valid(&ui.preferences) && ui_log_valid(&ui.log));
    for(unsigned row=0;row<4;row++) {
        ui.page=UI_HOME;ui_tap(&ui,50,70+row*52);assert(ui.page!=UI_HOME && ui.page<UI_PAGE_COUNT);
        ui_tap(&ui,30,20);assert(ui.page==UI_HOME);
    }
    ui.page=UI_AUDIO;
    assert(ui_tap(&ui,40,140)==UI_AUDIO_PREV && ui_tap(&ui,180,140)==UI_AUDIO_NEXT);
    assert(ui_tap(&ui,100,200)==UI_AUDIO_LOW && ui_tap(&ui,100,240)==UI_AUDIO_HIGH);
    ui.page=UI_LINK;ui_tap(&ui,60,290);assert(ui.confirm_ota && ui.page==UI_LINK);
    assert(ui_tap(&ui,60,180)==UI_LINK && !ui.confirm_ota);                     /* Cancel */
    ui_tap(&ui,60,290);assert(ui_tap(&ui,170,180)==UI_OTA_START && !ui.confirm_ota);
    ui_tap(&ui,180,290);assert(ui.page==UI_AUDIO && !ui.confirm_ota);           /* Sound */
    ui.page=UI_LINK;ui_tap(&ui,60,80);assert(ui.confirm_transport);              /* Connection */
    assert(ui_tap(&ui,60,180)==UI_LINK && !ui.confirm_transport);               /* Cancel */
    ui_tap(&ui,60,80);assert(ui_tap(&ui,170,180)==UI_TRANSPORT_TOGGLE && !ui.confirm_transport);
    assert(ui_tap(&ui,170,80)==UI_PAIR_MODE && !ui.confirm_transport);           /* Pairing half */
    ui.page=UI_SPECTRUM;ui_tap(&ui,40,255);assert(ui.held);ui_tap(&ui,40,255);assert(!ui.held);
    unsigned view=ui.preferences.view;ui_tap(&ui,110,255);assert(ui.preferences.view==(view+1)%3);
    ui.page=UI_SETTINGS;for(unsigned row=0;row<4;row++)ui_tap(&ui,80,70+row*36);
    assert(ui_preferences_valid(&ui.preferences) && ui.preferences_dirty);
    scout_sweep_t sweep={.low=2400,.high=2484,.sequence=1000,.sweep_us=12000};
    memset(sweep.level,-80,SCOUT_BINS);sweep.level[55]=-30;
    ui_observe(&ui,&sweep,1000000);ui_observe(&ui,&sweep,1200000);assert(!ui.log.count);
    ui_observe(&ui,&sweep,1400000);assert(ui.log.count==1 && ui.log.entry[0].hits==1);
    ui_observe(&ui,&sweep,1600000);assert(ui.log.count==1 && ui.log.entry[0].hits==2);
    ui.page=UI_SETTINGS;ui_tap(&ui,60,220);assert(ui.confirm_clear);
    ui_tap(&ui,50,180);assert(!ui.confirm_clear && ui.log.count==1);
    ui_tap(&ui,60,220);ui_tap(&ui,170,180);assert(!ui.log.count && ui.log_dirty);
    for(unsigned i=0;i<40;i++)ui_record(&ui,UI_RF,5362+10*i,-40,NULL,1000000*i);
    assert(ui.log.count==UI_LOG_SIZE && ui_log_valid(&ui.log));
    ui_log_t corrupt=ui.log;corrupt.count=UI_LOG_SIZE+1;assert(!ui_log_valid(&corrupt));
    corrupt=ui.log;corrupt.entry[0].id[20]='X';assert(!ui_log_valid(&corrupt));
    ui.page=UI_LOG;ui.log_page=0;ui_tap(&ui,50,72);assert(ui.page==UI_DETAIL && !ui.selection);
    ui_tap(&ui,40,20);assert(ui.page==UI_LOG);
    pixels=guarded+1;guarded[0]=guarded[WIDTH*HEIGHT+1]=0xabcd;
    shown[0]=sweep;shown[1]=sweep;shown[1].low=5362;shown[1].high=5945;
    for(unsigned b=0;b<2;b++)for(unsigned bin=0;bin<SCOUT_BINS;bin++) {
        peaks[b][bin]=shown[b].level[bin];
        for(unsigned row=0;row<HISTORY;row++)history[b][row][bin]=(int8_t)(-80+(bin*3+row*5)%40);
    }
    scout_features.ble_available=true;scout_features.rid_channel=6;
    scout_features.elrs_hops=2;scout_features.elrs_mhz=2440;scout_features.elrs_sf=7;scout_features.elrs_score=89;
    scout_features.aircraft[0].seen=1000000;scout_features.aircraft[0].packet.transport=1;
    scout_features.aircraft[0].packet.rssi=-65;strcpy(scout_features.aircraft[0].packet.id,"TEST-RID-12345678901");
    ui.preferences=(ui_preferences_t){UI_HOME,2,1,12};
    for(unsigned page=0;page<UI_PAGE_COUNT;page++) {
        ui.page=page;ui.confirm_clear=false;ui_render(&sweep,false,2000000);image(argc>1?argv[1]:NULL,page);
        assert(guarded[0]==0xabcd && guarded[WIDTH*HEIGHT+1]==0xabcd);
        ui.confirm_clear=true;ui_render(&sweep,true,2000000);
        assert(guarded[0]==0xabcd && guarded[WIDTH*HEIGHT+1]==0xabcd);
    }
    for(unsigned pack=0;pack<GEIGER_PACK_COUNT;pack++) {
        scout_audio_pack=pack;ui.page=UI_AUDIO;ui.confirm_clear=false;ui_render(&sweep,true,2000000);
        assert(guarded[0]==0xabcd && guarded[WIDTH*HEIGHT+1]==0xabcd);
    }
    for(unsigned view=0;view<3;view++) {
        ui.preferences.view=(uint8_t)view;ui.page=UI_SPECTRUM;ui.confirm_clear=false;
        ui_render(&sweep,true,2000000);assert(guarded[0]==0xabcd && guarded[WIDTH*HEIGHT+1]==0xabcd);
    }
    const unsigned ota_states[]={LINK_OTA_IDLE,LINK_OTA_RECEIVING,LINK_OTA_DONE,LINK_OTA_FAILED};
    for(unsigned i=0;i<4;i++) {
        scout_link.ota_state=ota_states[i];scout_link.ota_error=LINK_OTA_NO_SLOT;scout_link.ota_done=400000;scout_link.ota_total=804464;
        scout_link.c5_window=i==0;ui.page=UI_LINK;ui.confirm_clear=false;ui.confirm_ota=i==3;ui_render(&sweep,true,2000000);
        assert(guarded[0]==0xabcd && guarded[WIDTH*HEIGHT+1]==0xabcd);
        scout_link.transport=i&1?LINK_WIRED:LINK_WIRELESS;scout_link.online=i>1;ui.confirm_ota=false;ui.confirm_transport=i==2;
        ui_render(&sweep,true,2000000);assert(guarded[0]==0xabcd && guarded[WIDTH*HEIGHT+1]==0xabcd);
        ui.confirm_transport=false;
    }
    ui.confirm_ota=false;scout_link=(scout_link_state_t){0};
    ui.confirm_clear=false;
    for(unsigned i=0;i<10000;i++) {
        ui_tap(&ui,(int)(i*173%280)-20,(int)(i*197%320)-20);
        assert(ui.page<UI_PAGE_COUNT && ui_preferences_valid(&ui.preferences));
    }
    puts("S3 UI: navigation, hold/view, confirmation, repeat logging, persistence validation and all page render bounds passed");
}
