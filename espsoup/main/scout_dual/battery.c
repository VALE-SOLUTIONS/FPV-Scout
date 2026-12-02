/* SPDX-License-Identifier: GPL-3.0-or-later
 * Waveshare schematic: GPIO1 ADC1_CH0, R3 200k / R7 100k, VBAT=3*VADC.
 * https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.69
 * Headless C5 Mini: IO4 ADC1_CH3, 100k / 100k, VBAT=2*VADC. */
#include "battery.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#if CONFIG_IDF_TARGET_ESP32C5
#define BAT_CHANNEL ADC_CHANNEL_3
#define BAT_ATTEN ADC_ATTEN_DB_12   /* up to 2.1 V at the divider */
#define BAT_SCALE 2
#else
#define BAT_CHANNEL ADC_CHANNEL_0
#define BAT_ATTEN ADC_ATTEN_DB_6
#define BAT_SCALE 3
#endif
scout_battery_t scout_battery;
static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t calibration;
static int64_t next_sample;
void scout_battery_init(void) {
    const adc_oneshot_unit_init_cfg_t unit={.unit_id=ADC_UNIT_1};
    const adc_oneshot_chan_cfg_t channel={.atten=BAT_ATTEN,.bitwidth=ADC_BITWIDTH_DEFAULT};
    scout_battery.error=adc_oneshot_new_unit(&unit,&adc);if(scout_battery.error)return;
    scout_battery.error=adc_oneshot_config_channel(adc,BAT_CHANNEL,&channel);if(scout_battery.error)return;
    const adc_cali_curve_fitting_config_t config={.unit_id=ADC_UNIT_1,.chan=BAT_CHANNEL,.atten=BAT_ATTEN,.bitwidth=ADC_BITWIDTH_DEFAULT};
    scout_battery.error=adc_cali_create_scheme_curve_fitting(&config,&calibration);
}
void scout_battery_poll(int64_t now) {
    if(!adc || !calibration || now<next_sample)return;
    next_sample=now+1000000;
    int readings[16];
    for(unsigned i=0;i<16;i++) {
        int raw;scout_battery.error=adc_oneshot_read(adc,BAT_CHANNEL,&raw);if(scout_battery.error)return;
        scout_battery.error=adc_cali_raw_to_voltage(calibration,raw,&readings[i]);if(scout_battery.error)return;
    }
    for(unsigned i=1;i<16;i++)for(unsigned j=i;j && readings[j]<readings[j-1];j--){int t=readings[j];readings[j]=readings[j-1];readings[j-1]=t;}
    scout_battery.millivolts=BAT_SCALE*(readings[7]+readings[8])/2;scout_battery.sampled=now;
}
