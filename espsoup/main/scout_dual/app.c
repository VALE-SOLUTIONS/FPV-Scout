/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "scout_dual.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdio.h>
#if CONFIG_IDF_TARGET_ESP32S3
#include "features.h"
#include "ui_state.h"
#include "hal/usb_serial_jtag_ll.h"
static void console_poll(void) {
    static char line[80];static unsigned used;static bool overflow;
    char byte;unsigned count=0;
    /* Same bounded native-USB FIFO reader as common/burst_serial.c. The IDF
     * nonblocking VFS reader reports no available bytes without an RX driver. */
    while(count++<128 && usb_serial_jtag_ll_read_rxfifo((uint8_t *)&byte,1)==1) {
        if(byte=='\n' || byte=='\r') {
            if(used && !overflow) {line[used]=0;scout_display_command(line);}
            used=0;overflow=false;
        } else if(used<sizeof(line)-1)line[used++]=byte;
        else overflow=true;
    }
}
#endif

void app_main(void) {
    esp_log_level_set("*", ESP_LOG_WARN);
    scout_radio_init();
    uart_config_t uart = {.baud_rate=460800, .data_bits=UART_DATA_8_BITS,
        .parity=UART_PARITY_DISABLE, .stop_bits=UART_STOP_BITS_1,
        .flow_ctrl=UART_HW_FLOWCTRL_DISABLE, .source_clk=UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_1, &uart));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_1, CONFIG_SCOUT_LINK_TX, CONFIG_SCOUT_LINK_RX,
                               UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_1, 2048, 0, 0, NULL, 0));
    scout_sweep_t local;
#if CONFIG_IDF_TARGET_ESP32S3
    scout_sweep_t remote={.low=5362, .high=5945};
    memset(remote.level, SCOUT_MISSING, sizeof(remote.level));
    scout_parser_t parser={0};
    int64_t remote_at=0, draw_at=0;
    scout_display_init();
    scout_scan_init(&local, 2400, 2484);
    printf("SCOUT S3-C5 UI ready; S3 2400-2484 MHz; UART1 TX=%d RX=%d 460800\n",
           CONFIG_SCOUT_LINK_TX, CONFIG_SCOUT_LINK_RX);
#else
    scout_scan_init(&local, 5362, 5945);
    printf("SCOUT S3-C5 C5 ready; 5362-5945 MHz; UART1 TX=%d RX=%d 460800\n",
           CONFIG_SCOUT_LINK_TX, CONFIG_SCOUT_LINK_RX);
#endif
    int64_t report_at=0;
    for (;;) {
#if CONFIG_IDF_TARGET_ESP32S3
        console_poll();
        unsigned page=scout_display_page();
        scout_features_mode(page);
        bool finished=false;
        if(page==UI_RID)scout_features_poll(esp_timer_get_time());
        else {
            finished=scout_scan_step(&local);
            if(page==UI_CONTROL)scout_control_step(esp_timer_get_time());
        }
        if (finished) scout_display_history(&local, false);
        uint8_t incoming[256];
        int count = uart_read_bytes(UART_NUM_1, incoming, sizeof(incoming), 0);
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
        bool finished=scout_scan_step(&local);
        if (finished) {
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
