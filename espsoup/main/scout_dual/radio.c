/* SPDX-License-Identifier: GPL-3.0-or-later
 * Bounded snapshot adapters from targets/esp32s3/receiver.c and
 * families/c5_c6_c61/receiver.c. Original ESPsoup / ESP-SDR notices apply.
 * No association, probe requests, or RF transmit commands are used. */
#include "scout_dual.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_phy_cert_test.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "heap_memory_layout.h"
#include "nvs_flash.h"
#include "soc/soc.h"
extern void force_rx_gain(unsigned, unsigned, unsigned);
int64_t scout_radio_last_t0;

int cmd_parse(char *cmd, char *name, int *argc, char **argv) {
    (void)cmd; (void)name; (void)argc; (void)argv; return -1;
}
#if CONFIG_IDF_TARGET_ESP32S3
SOC_RESERVE_MEMORY_REGION(0x3fcd0000, 0x3fce0000, scout_s3_dump);
#define IQ_BUFFER ((uint32_t *)0x3fcd0000)
extern void set_chanfreq(unsigned, unsigned);
extern void set_rf_freq_offset(unsigned, unsigned, int);
extern void stop_tx_tone(unsigned);
extern void rom_pbus_workmode(void);
extern void rom_pbus_xpd_tx_off(void);
extern void rom_pbus_xpd_rx_on(unsigned);
extern void rom_set_rxclk_en(unsigned);
#else
/* Reuse SignalScout's 5 GHz tuning path (including phy_param crystal selection). */
#include "../targets/esp32c5/chip.h"
extern void phy_stop_tx_tone(unsigned);
extern void phy_pbus_workmode(void);
extern void phy_pbus_xpd_tx_off(void);
extern void phy_pbus_xpd_rx_on(unsigned);
extern void phy_set_rxclk_en(unsigned);
#endif

void scout_radio_init(void) {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase()); e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.static_rx_buf_num = 4;
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    /* Unassociated station mode enables ESP-NOW; no AP connection is requested. */
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
    ESP_ERROR_CHECK(esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE));
}

bool scout_radio_snapshot(unsigned mhz, unsigned n, unsigned rate, const uint32_t **words) {
    if(n<256 || n>16380) return false;
#if CONFIG_IDF_TARGET_ESP32S3
    if(rate!=1 && rate!=6)return false;
    if(mhz<2400 || mhz>2484) return false;
    bool channel=mhz>=2412 && mhz<=2472 && (mhz-2412)%5==0;
    set_chanfreq(channel?mhz:2412, 0);
    if(!channel) set_rf_freq_offset(0,mhz,0);
    stop_tx_tone(1); rom_pbus_workmode(); rom_pbus_xpd_tx_off();
    rom_pbus_xpd_rx_on(1); rom_set_rxclk_en(1);
#else
    if(rate>5)return false;
    phy_chip_set_chan(mhz, 0);
    phy_stop_tx_tone(1); phy_pbus_workmode(); phy_pbus_xpd_tx_off();
    phy_pbus_xpd_rx_on(1); phy_set_rxclk_en(1);
#endif
    force_rx_gain(0, 0, 0); /* Explicitly release forced gain, matching the existing hardware-AGC mode. */
    esp_rom_delay_us(150);
    for (unsigned i = 0; i < n; i++) IQ_BUFFER[i] = 0xa5a0055au;
#if CONFIG_IDF_TARGET_ESP32S3
    uint32_t owner = REG_READ(0x600c101c);
    REG_WRITE(0x60033d5c, 0);
    REG_WRITE(0x60033d90, (1u<<6)|(2u<<12)|(3u<<18));
    REG_WRITE(0x600c101c, (owner & ~15u) | 4u);
    /* Existing validated S3 40 MS/s native dump path (divider 1). */
    uint32_t ctrl = 0x80000000u | (rate==1?(1u<<15):(1u<<16)) | n;
    scout_radio_last_t0=esp_timer_get_time();
    REG_WRITE(0x60033d5c, ctrl); REG_WRITE(0x60033d5c, ctrl|(1u<<19));
    REG_WRITE(0x60033d5c, ctrl);
    int64_t start = esp_timer_get_time();
    while (!(REG_READ(0x60033d5c)&(1u<<18)) && esp_timer_get_time()-start < 20000) {}
    bool done = (REG_READ(0x60033d5c)&(1u<<18)) != 0;
    REG_WRITE(0x60033d5c, 0); REG_WRITE(0x600c101c, owner);
#else
    uint32_t owner = REG_READ(SRAM_OWNER_REG);
    for (unsigned i = 0; i < 4; i++) IQ_BUFFER[n+i] = 0x5a5aa5a5u ^ i;
    /* Same finite register engine as c5_engine.h, using the upper bank here.
     * Unlike the vendor adctrig path, every completion wait is bounded. */
    REG_WRITE(0x600a9004,0);
    REG_WRITE(0x600a9008,(REG_READ(0x600a9008)&~0x00e00000u)|((rate&7u)<<21));
    REG_WRITE(0x600a9c04,0xffffffffu);REG_SET_BIT(0x600a0800,4);
    REG_WRITE(0x600a9004,n&0x1ffffu);
    REG_WRITE(0x600a9018,(REG_READ(0x600a9018)&~0x00ffffffu)|24u|(25u<<6)|(26u<<12)|(27u<<18));
    REG_SET_BIT(0x600a9018,1u<<24);
    REG_WRITE(SRAM_OWNER_REG,(owner&~0x10f00u)|0x10200u);
    __asm__ volatile("fence rw,rw":::"memory");
    static bool gate_checked;
    if(!gate_checked){if(REG_READ(0x600a20b4)&1u)REG_CLR_BIT(0x600a20b4,1u);gate_checked=true;}
    REG_WRITE(0x600a9008,(REG_READ(0x600a9008)&~0x001e0000u)|(15u<<17));
    scout_radio_last_t0=esp_timer_get_time();
    REG_SET_BIT(0x600a9004,1u<<31);REG_SET_BIT(0x600a9004,1u<<19);REG_CLR_BIT(0x600a9004,1u<<19);
    while(!(REG_READ(0x600a9004)&(1u<<18)) && esp_timer_get_time()-scout_radio_last_t0<20000){}
    bool done=(REG_READ(0x600a9004)&(1u<<18))!=0;
    REG_WRITE(0x600a9004,0);
    REG_WRITE(SRAM_OWNER_REG, owner);
    __asm__ volatile("fence rw,rw":::"memory");
    for (unsigned i = 0; i < 4; i++)
        if (IQ_BUFFER[n+i] != (0x5a5aa5a5u ^ i)) done = false;
#endif
    for (unsigned i = 0; i < n; i++) if (IQ_BUFFER[i] == 0xa5a0055au) done = false;
    *words = IQ_BUFFER;
    return done;
}
bool scout_radio_capture(unsigned mhz, const uint32_t **words) {
    return scout_radio_snapshot(mhz,SCOUT_NFFT,1,words);
}
