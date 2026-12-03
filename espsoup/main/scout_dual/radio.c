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
/* Reuse SignalScout's 5 GHz tuning path (including phy_param crystal selection). */
#include "../targets/esp32c5/chip.h"
extern void phy_stop_tx_tone(unsigned);
extern void phy_pbus_workmode(void);
extern void phy_pbus_xpd_tx_off(void);
extern void phy_pbus_xpd_rx_on(unsigned);
extern void phy_set_rxclk_en(unsigned);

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
    if(rate>5)return false;
    phy_chip_set_chan(mhz, 0);
    phy_stop_tx_tone(1); phy_pbus_workmode(); phy_pbus_xpd_tx_off();
    phy_pbus_xpd_rx_on(1); phy_set_rxclk_en(1);
    force_rx_gain(0, 0, 0); /* Explicitly release forced gain, matching the existing hardware-AGC mode. */
    esp_rom_delay_us(150);
    for (unsigned i = 0; i < n; i++) IQ_BUFFER[i] = 0xa5a0055au;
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
    for (unsigned i = 0; i < n; i++) if (IQ_BUFFER[i] == 0xa5a0055au) done = false;
    *words = IQ_BUFFER;
    return done;
}
bool scout_radio_capture(unsigned mhz, const uint32_t **words) {
    return scout_radio_snapshot(mhz,SCOUT_NFFT,1,words);
}
