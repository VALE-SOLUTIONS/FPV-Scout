/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "scout_dual.h"
#include "link.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdio.h>
#include "esp_system.h"
#include "hal/usb_serial_jtag_ll.h"
#if CONFIG_IDF_TARGET_ESP32S3
#include "features.h"
#include "ui_state.h"
#endif
static void console_poll(void) {
    static char line[80];static unsigned used;static bool overflow;
    char byte;unsigned count=0;
    /* Same bounded native-USB FIFO reader as common/burst_serial.c. The IDF
     * nonblocking VFS reader reports no available bytes without an RX driver. */
    while(count++<128 && usb_serial_jtag_ll_read_rxfifo((uint8_t *)&byte,1)==1) {
        if(byte=='\n' || byte=='\r') {
            if(used && !overflow) {
                line[used]=0;
                if(!strcmp(line,"LINK REBOOT"))esp_restart();
                else if(!strcmp(line,"LINK FORGET"))scout_link_forget();
                else if(!strcmp(line,"LINK CONFIRM"))scout_link_confirm();
                else if(!strcmp(line,"LINK MODE 0"))scout_link_set_mode(LINK_CONFIRM);
                else if(!strcmp(line,"LINK MODE 1"))scout_link_set_mode(LINK_AUTO);
                else if(!strcmp(line,"LINK HOLD 1"))scout_link_hold=true;
                else if(!strcmp(line,"LINK HOLD 0"))scout_link_hold=false;
                else if(!strcmp(line,"LINK OTA"))(void)scout_link_ota_start(true);
                else if(!strcmp(line,"LINK WIRED"))scout_link_set_transport(LINK_WIRED);
                else if(!strcmp(line,"LINK WIRELESS"))scout_link_set_transport(LINK_WIRELESS);
                /* Bench check: the C5 must refuse this unless its BOOT window is open. */
                else if(!strcmp(line,"LINK OTA UNCONFIRMED"))(void)scout_link_ota_start(false);
                else if(!strcmp(line,"LINK OTA?"))
                    printf("LINK OTA state=%u error=%u (%s) done=%lu total=%lu window=%u\n",scout_link.ota_state,scout_link.ota_error,
                           link_ota_error_text(scout_link.ota_error),(unsigned long)scout_link.ota_done,(unsigned long)scout_link.ota_total,scout_link.c5_window);
                else if(!strcmp(line,"LINK STATE"))
                    printf("LINK STATE transport=%s ready=%u paired=%u online=%u candidate=%u mode=%u error=%d rx=%lu tx=%lu packets=%lu tx_ok=%lu tx_failed=%lu hold=%u\n",
                           scout_link.transport==LINK_WIRED?"wired":"wireless",scout_link.ready,scout_link.paired,scout_link.online,scout_link.candidate,scout_link.mode,scout_link.error,
                           (unsigned long)scout_link.received,(unsigned long)scout_link.sent,(unsigned long)scout_link.rx_packets,
                           (unsigned long)scout_link.tx_ok,(unsigned long)scout_link.tx_failed,scout_link_hold);
#if CONFIG_IDF_TARGET_ESP32S3
                else scout_display_command(line);
#endif
            }
            used=0;overflow=false;
        } else if(used<sizeof(line)-1)line[used++]=byte;
        else overflow=true;
    }
}

void app_main(void) {
    esp_log_level_set("*", ESP_LOG_WARN);
    scout_radio_init();
    scout_link_init();   /* installs UART1; wired mode carries the whole link over it */
    const bool wired=scout_link.transport==LINK_WIRED;
    scout_sweep_t local;
#if CONFIG_IDF_TARGET_ESP32S3
    scout_sweep_t remote={.low=5362, .high=5945};
    memset(remote.level, SCOUT_MISSING, sizeof(remote.level));
    scout_parser_t parser={0};
    int64_t remote_at=0, draw_at=0;
    scout_display_init();
    scout_scan_init(&local, 2400, 2484);
    printf("SCOUT S3-C5 UI ready; S3 2400-2484 MHz; UART1 TX=%d RX=%d %d; %s\n",
           CONFIG_SCOUT_LINK_TX, CONFIG_SCOUT_LINK_RX, LINK_UART_BAUD, wired?"wired":"wireless");
#else
    scout_scan_init(&local, 5362, 5945);
    printf("SCOUT S3-C5 C5 ready; 5362-5945 MHz; UART1 TX=%d RX=%d %d; %s\n",
           CONFIG_SCOUT_LINK_TX, CONFIG_SCOUT_LINK_RX, LINK_UART_BAUD, wired?"wired":"wireless");
#endif
    int64_t report_at=0;
    for (;;) {
        console_poll();
#if CONFIG_IDF_TARGET_ESP32S3
        scout_display_input();
        bool packet_radio=scout_display_packet_radio();
        bool finished=false;
        uint32_t before_remote=remote.sequence;
        bool link_window=scout_link_step(esp_timer_get_time(),&local,&remote,packet_radio);
        if(remote.sequence!=before_remote){remote_at=esp_timer_get_time();scout_display_history(&remote,true);}
        if(!packet_radio && !link_window) {
            finished=scout_scan_step(&local);

        }
        if (finished) scout_display_history(&local, false);
        if(!link_window && !scout_display_touch_pending())scout_display_tick();
        uint8_t incoming[256];   /* wireless mode only: raw one-way sweep reports */
        int count = wired ? 0 : uart_read_bytes(UART_NUM_1, incoming, sizeof(incoming), 0);
        for (int i=0; i<count; i++) {
            scout_sweep_t packet;
            if (scout_parse(&parser, incoming[i], &packet)) {
                remote=packet; remote_at=esp_timer_get_time();
                scout_display_history(&remote, true);
            }
        }
        int64_t now=esp_timer_get_time();
        if (now-draw_at >= 100000) {
            scout_display_update(&local, &remote, scout_remote_live(now, remote_at)); draw_at=now;
        }
#else
        bool link_window=scout_link_step(esp_timer_get_time(),&local,NULL,false);
        bool finished=!link_window && scout_scan_step(&local);
        if (finished && !wired) {   /* wired mode sends sweeps as link replies instead */
            uint8_t packet[SCOUT_WIRE_BYTES]; scout_encode(&local, packet);
            int sent=uart_write_bytes(UART_NUM_1, packet, sizeof(packet));
            if (sent != sizeof(packet)) printf("SCOUT C5 UART write failed: %d\n", sent);
        }
        int64_t now=esp_timer_get_time();
#endif
        if (now-report_at >= 2000000) {
            int peak=scout_peak(&local);
            printf("SCOUT %s seq=%"PRIu32" sweep_us=%"PRIu32" errors=%"PRIu32" peak=%u level=%d"
#if CONFIG_IDF_TARGET_ESP32S3
                   " C5=%s remote_seq=%"PRIu32
#endif
                   "\n", CONFIG_IDF_TARGET, local.sequence, local.sweep_us, local.errors,
                   peak<0?0:scout_bin_mhz(&local, peak), peak<0?SCOUT_MISSING:local.level[peak]
#if CONFIG_IDF_TARGET_ESP32S3
                   , scout_remote_live(now, remote_at)?"LIVE":"WAIT", remote.sequence
#endif
            ); report_at=now;
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}
