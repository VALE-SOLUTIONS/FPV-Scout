/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "voice206.h"
#include "voice_policy.h"
#include "board206.h"
#include "geiger.h"
#include "es8311.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>
bool scout_audio_enabled=true,scout_voice_enabled;
unsigned scout_audio_pack=GEIGER_CLASSIC,scout_voice_played,scout_voice_dropped;
int scout_audio_error;
#define AUDIO_RATE 24000u
static geiger_clock_t tones;
static voice_policy_t policy;
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static i2s_chan_handle_t tx;
static QueueHandle_t requests;
typedef struct {unsigned id;bool test;} request_t;
typedef struct {const uint8_t *start,*end;} clip_t;
#define DECLARE_CLIP(name) extern const uint8_t _binary_##name##_pcm_start[],_binary_##name##_pcm_end[];
DECLARE_CLIP(test) DECLARE_CLIP(low) DECLARE_CLIP(critical) DECLARE_CLIP(link)
DECLARE_CLIP(analog) DECLARE_CLIP(digital) DECLARE_CLIP(control) DECLARE_CLIP(remote)
#define CLIP(name) {_binary_##name##_pcm_start,_binary_##name##_pcm_end}
static const clip_t clips[]={CLIP(test),CLIP(low),CLIP(critical),CLIP(link),CLIP(analog),CLIP(digital),CLIP(control),CLIP(remote)};
static void audio_task(void *arg) {
    (void)arg;int16_t samples[256*2];request_t current={0};
    const uint8_t *cursor=NULL,*end=NULL;uint32_t phase=0;unsigned hz=0;
    for(;;) {
        if(!cursor && xQueueReceive(requests,&current,0)==pdTRUE) {
            if(current.id<VOICE_COUNT && (scout_voice_enabled || current.test)) {
                cursor=clips[current.id].start;end=clips[current.id].end;
                scout_voice_played++;printf("VOICE PLAY id=%u test=%u\n",current.id,current.test);
            }
        }
        int64_t now=esp_timer_get_time();
        for(unsigned i=0;i<256;i++) {
            int16_t value=0;
            if(cursor && !current.test && !scout_voice_enabled)cursor=NULL;
            if(cursor) {
                value=(int16_t)((uint16_t)cursor[0]|((uint16_t)cursor[1]<<8));cursor+=2;
                value=(int16_t)(value*3/4);
                if(cursor>=end)cursor=NULL;
            } else {
                if(!(i%32)) {
                    portENTER_CRITICAL(&mux);hz=geiger_step(&tones,now+(int64_t)i*1000000/AUDIO_RATE);portEXIT_CRITICAL(&mux);
                }
                phase+=hz;
                if(phase>=AUDIO_RATE)phase-=AUDIO_RATE;
                value=hz?(phase<AUDIO_RATE/2?1400:-1400):0;
            }
            samples[i*2]=samples[i*2+1]=value;
        }
        size_t written=0;
        esp_err_t error=i2s_channel_write(tx,samples,sizeof(samples),&written,100);
        if(error || written!=sizeof(samples)) {
            scout_audio_error=error?error:ESP_FAIL;
            (void)gpio_set_level(46,0);vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}
static esp_err_t save_u8(const char *key,unsigned value) {
    nvs_handle_t h;esp_err_t e=nvs_open("scout_audio",NVS_READWRITE,&h);
    if(e==ESP_OK){e=nvs_set_u8(h,key,(uint8_t)value);if(!e)e=nvs_commit(h);nvs_close(h);}
    return e;
}
static esp_err_t initialize(void) {
    nvs_handle_t h;
    if(nvs_open("scout_audio",NVS_READONLY,&h)==ESP_OK) {
        uint8_t v=1;if(nvs_get_u8(h,"enabled",&v)==ESP_OK)scout_audio_enabled=v==1;
        if(nvs_get_u8(h,"pack_v1",&v)==ESP_OK && v<GEIGER_PACK_COUNT)scout_audio_pack=v;
        if(nvs_get_u8(h,"voice_v1",&v)==ESP_OK)scout_voice_enabled=v==1;
        nvs_close(h);
    }
    tones.enabled=scout_audio_enabled;tones.pack=scout_audio_pack;
    gpio_config_t amp={.pin_bit_mask=1ULL<<46,.mode=GPIO_MODE_OUTPUT};
    esp_err_t e=gpio_config(&amp);if(e)return e;(void)gpio_set_level(46,0);
    i2s_chan_config_t channel=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
    if((e=i2s_new_channel(&channel,&tx,NULL)))return e;
    i2s_std_config_t cfg={.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO),
        .gpio_cfg={.mclk=16,.bclk=41,.ws=45,.dout=40,.din=I2S_GPIO_UNUSED}};
    if((e=i2s_channel_init_std_mode(tx,&cfg)))return e;
    if((e=i2s_channel_enable(tx)))return e;
    es8311_handle_t codec=es8311_create(0,ES8311_ADDRESS_0);if(!codec)return ESP_ERR_NO_MEM;
    const es8311_clock_config_t clock={.mclk_from_mclk_pin=true,.mclk_frequency=AUDIO_RATE*256,.sample_frequency=AUDIO_RATE};
    if((e=es8311_init(codec,&clock,ES8311_RESOLUTION_16,ES8311_RESOLUTION_16)))return e;
    if((e=es8311_voice_volume_set(codec,65,NULL)))return e;
    requests=xQueueCreate(1,sizeof(request_t));if(!requests)return ESP_ERR_NO_MEM;
    if(xTaskCreate(audio_task,"scout_audio",4096,NULL,4,NULL)!=pdPASS)return ESP_ERR_NO_MEM;
    (void)gpio_set_level(46,1);return ESP_OK;
}
void scout_audio_init(void){scout_audio_error=initialize();printf("AUDIO206 error=%d voice=%u\n",scout_audio_error,scout_voice_enabled);}
void scout_audio_observe(unsigned band,unsigned contrast,int64_t now) {
    if(band>1)return;
    portENTER_CRITICAL(&mux);tones.strength[band]=contrast;tones.seen[band]=now;portEXIT_CRITICAL(&mux);
}
void scout_audio_enable(bool enabled) {
    scout_audio_error=save_u8("enabled",enabled);if(scout_audio_error)return;

    scout_audio_enabled=enabled;portENTER_CRITICAL(&mux);tones.enabled=enabled;portEXIT_CRITICAL(&mux);
}
void scout_audio_set_pack(unsigned pack) {
    if(pack>=GEIGER_PACK_COUNT)return;
    scout_audio_error=save_u8("pack_v1",pack);if(scout_audio_error)return;

    scout_audio_pack=pack;portENTER_CRITICAL(&mux);tones.pack=pack;tones.on=false;tones.next[0]=tones.next[1]=0;portEXIT_CRITICAL(&mux);
}
void scout_audio_test(unsigned band) {
    if(band>1 || scout_audio_error)return;
    portENTER_CRITICAL(&mux);tones.test_band=band;
    tones.test_until=esp_timer_get_time()+800000;tones.next[band]=0;portEXIT_CRITICAL(&mux);
}
void scout_voice_enable(bool enabled) {
    scout_audio_error=save_u8("voice_v1",enabled);if(scout_audio_error)return;

    scout_voice_enabled=enabled;
    if(enabled)memset(policy.next,0,sizeof(policy.next));
    if(!enabled && requests)xQueueReset(requests);
}
static void request(unsigned id,bool test) {
    request_t r={id,test};if(!requests || scout_audio_error || xQueueSend(requests,&r,0)!=pdTRUE)scout_voice_dropped++;
}
void scout_voice_test(void){request(VOICE_TEST,true);}
void scout_voice_poll(int64_t now,int mv,bool valid,bool paired,bool online,bool analog,bool digital,bool control,bool remote) {
    unsigned id=voice_policy_step(&policy,now,mv,valid,paired,online,analog,digital,control,remote);
    if(scout_voice_enabled && id<VOICE_COUNT)request(id,false);
}
