/* SPDX-License-Identifier: GPL-3.0-or-later. Waveshare passive buzzer GPIO42. */
#include "geiger.h"
#include "driver/ledc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
bool scout_audio_enabled=true;
unsigned scout_audio_pack=GEIGER_CLASSIC;
int scout_audio_error;
static geiger_clock_t clock_state;
static portMUX_TYPE audio_mux=portMUX_INITIALIZER_UNLOCKED;
static unsigned current_hz;
static bool initialized;
static void tick(void *arg) {
    (void)arg;unsigned hz;
    portENTER_CRITICAL(&audio_mux);hz=geiger_step(&clock_state,esp_timer_get_time());portEXIT_CRITICAL(&audio_mux);
    if(hz==current_hz)return;
    if(!hz)(void)ledc_stop(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,0);
    else {
        if(!ledc_set_freq(LEDC_LOW_SPEED_MODE,LEDC_TIMER_0,hz))return;
        (void)ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,128);
        (void)ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
    }
    current_hz=hz;
}
void scout_audio_init(void) {
    nvs_handle_t h;
    if(nvs_open("scout_audio",NVS_READONLY,&h)==ESP_OK) {
        uint8_t enabled=1;if(nvs_get_u8(h,"enabled",&enabled)==ESP_OK)scout_audio_enabled=enabled==1;
        uint8_t pack=0;if(nvs_get_u8(h,"pack_v1",&pack)==ESP_OK && pack<GEIGER_PACK_COUNT)scout_audio_pack=pack;nvs_close(h);
    }
    ledc_timer_config_t timer={.speed_mode=LEDC_LOW_SPEED_MODE,.duty_resolution=LEDC_TIMER_8_BIT,
        .timer_num=LEDC_TIMER_0,.freq_hz=GEIGER_LOW_HZ,.clk_cfg=LEDC_AUTO_CLK};
    scout_audio_error=ledc_timer_config(&timer);if(scout_audio_error)return;
    ledc_channel_config_t channel={.gpio_num=42,.speed_mode=LEDC_LOW_SPEED_MODE,.channel=LEDC_CHANNEL_0,
        .intr_type=LEDC_INTR_DISABLE,.timer_sel=LEDC_TIMER_0,.duty=0,.hpoint=0};
    scout_audio_error=ledc_channel_config(&channel);if(scout_audio_error)return;
    clock_state.enabled=scout_audio_enabled;clock_state.pack=scout_audio_pack;
    esp_timer_handle_t handle;
    const esp_timer_create_args_t args={.callback=tick,.name="scout_geiger",.dispatch_method=ESP_TIMER_TASK};
    scout_audio_error=esp_timer_create(&args,&handle);if(scout_audio_error)return;
    scout_audio_error=esp_timer_start_periodic(handle,2000);initialized=scout_audio_error==ESP_OK;
}
void scout_audio_observe(unsigned band,unsigned contrast,int64_t now) {
    if(band>1)return;
    portENTER_CRITICAL(&audio_mux);clock_state.strength[band]=contrast;clock_state.seen[band]=now;portEXIT_CRITICAL(&audio_mux);
}
void scout_audio_enable(bool enabled) {
    nvs_handle_t h;esp_err_t e=nvs_open("scout_audio",NVS_READWRITE,&h);
    if(e==ESP_OK){e=nvs_set_u8(h,"enabled",enabled?1:0);if(e==ESP_OK)e=nvs_commit(h);nvs_close(h);}
    scout_audio_error=e;if(e!=ESP_OK)return;
    scout_audio_enabled=enabled;
    portENTER_CRITICAL(&audio_mux);clock_state.enabled=enabled;portEXIT_CRITICAL(&audio_mux);
}
void scout_audio_test(unsigned band) {
    if(!initialized || band>1)return;
    portENTER_CRITICAL(&audio_mux);clock_state.test_band=band;clock_state.test_until=esp_timer_get_time()+800000;
    clock_state.next[band]=0;portEXIT_CRITICAL(&audio_mux);
}

void scout_audio_set_pack(unsigned pack) {
    if(pack>=GEIGER_PACK_COUNT)return;
    nvs_handle_t h;esp_err_t error=nvs_open("scout_audio",NVS_READWRITE,&h);
    if(error==ESP_OK){error=nvs_set_u8(h,"pack_v1",(uint8_t)pack);if(error==ESP_OK)error=nvs_commit(h);nvs_close(h);}
    scout_audio_error=error;if(error!=ESP_OK)return;
    scout_audio_pack=pack;
    portENTER_CRITICAL(&audio_mux);
    clock_state.pack=pack;clock_state.on=false;clock_state.next[0]=clock_state.next[1]=0;
    portEXIT_CRITICAL(&audio_mux);
}
