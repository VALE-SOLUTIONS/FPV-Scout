/* SPDX-License-Identifier: GPL-3.0-or-later
 * Pinout and CO5300 sequence: Waveshare BSP, vendor revision in docs/amoled206.md. */
#include "board206.h"
#include "battery.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t pmu;
static spi_device_handle_t panel;
scout_battery_t scout_battery={.percent=-1};
static int64_t next_battery;
i2c_master_dev_handle_t board206_device(unsigned address) {
    i2c_master_dev_handle_t dev=NULL;
    i2c_device_config_t cfg={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=address,.scl_speed_hz=400000};
    if(i2c_master_bus_add_device(bus,&cfg,&dev)!=ESP_OK)return NULL;
    return dev;
}
static esp_err_t read_pmu(uint8_t reg,uint8_t *data,unsigned n) {
    return i2c_master_transmit_receive(pmu,&reg,1,data,n,100);
}
static void output(int pin,int level) {
    ESP_ERROR_CHECK(gpio_reset_pin(pin));ESP_ERROR_CHECK(gpio_set_direction(pin,GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(pin,level));
}
static void command(uint8_t cmd,const uint8_t *data,unsigned n) {
    spi_transaction_t t={.cmd=0x02,.addr=(uint32_t)cmd<<8,.length=n*8,.tx_buffer=data};
    ESP_ERROR_CHECK(spi_device_polling_transmit(panel,&t));
}
static void byte_command(uint8_t cmd,uint8_t value){command(cmd,&value,1);}
void board206_init(i2c_master_dev_handle_t *touch) {
    i2c_master_bus_config_t cfg={.i2c_port=I2C_NUM_0,.sda_io_num=15,.scl_io_num=14,
        .clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg,&bus));
    pmu=board206_device(0x34);ESP_ERROR_CHECK(pmu?ESP_OK:ESP_ERR_NO_MEM);
    uint8_t adc;ESP_ERROR_CHECK(read_pmu(0x30,&adc,1));
    /* Enable battery, VBUS and system measurements; retain all power-rail and charger settings. */
    uint8_t enable[]={0x30,(uint8_t)(adc|0x0d)};
    ESP_ERROR_CHECK(i2c_master_transmit(pmu,enable,sizeof(enable),100));
    spi_bus_config_t spi={.sclk_io_num=11,.data0_io_num=4,.data1_io_num=5,
        .data2_io_num=6,.data3_io_num=7,.max_transfer_sz=410*16*2};
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST,&spi,SPI_DMA_CH_AUTO));
    spi_device_interface_config_t device={.clock_speed_hz=40000000,.mode=0,.spics_io_num=12,
        .queue_size=1,.command_bits=8,.address_bits=24,.flags=SPI_DEVICE_HALFDUPLEX};
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST,&device,&panel));
    output(8,0);vTaskDelay(pdMS_TO_TICKS(20));gpio_set_level(8,1);vTaskDelay(pdMS_TO_TICKS(120));
    command(0x11,NULL,0);vTaskDelay(pdMS_TO_TICKS(120));
    byte_command(0xc4,0x80);byte_command(0x3a,0x55);byte_command(0x36,0);
    const uint8_t tear[]={1,0xd1};command(0x44,tear,2);byte_command(0x35,0);
    byte_command(0x53,0x20);byte_command(0x63,0xff);byte_command(0x51,0);
    command(0x29,NULL,0);vTaskDelay(pdMS_TO_TICKS(10));
    output(9,0);vTaskDelay(pdMS_TO_TICKS(10));gpio_set_level(9,1);vTaskDelay(pdMS_TO_TICKS(100));
    *touch=board206_device(0x38);ESP_ERROR_CHECK(*touch?ESP_OK:ESP_ERR_NO_MEM);
    printf("AMOLED206 ready panel=410x502 touch=0x38 pmu=0x34\n");
}
void board206_blit(unsigned y,unsigned rows,const uint16_t *pixels) {
    const uint8_t x[]={0,22,1,0xaf};
    unsigned bottom=y+rows-1;
    const uint8_t r[]={y>>8,y&255,bottom>>8,bottom&255};
    command(0x2a,x,4);command(0x2b,r,4);
    spi_transaction_t t={.cmd=0x32,.addr=0x2c00,.length=410*rows*16,
        .tx_buffer=pixels,.flags=SPI_TRANS_MODE_QIO};
    ESP_ERROR_CHECK(spi_device_polling_transmit(panel,&t));
    static bool visible;
    if(!visible && bottom==501){byte_command(0x51,160);visible=true;}
}
void scout_battery_init(void){scout_battery.error=ESP_OK;}
void scout_battery_poll(int64_t now) {
    if(now<next_battery)return;
    next_battery=now+1000000;
    uint8_t state,raw[2],percent;
    scout_battery.error=read_pmu(0,&state,1);if(scout_battery.error)return;

    if(!(state&8)){scout_battery.millivolts=0;scout_battery.sampled=0;scout_battery.percent=-1;return;
    }
    scout_battery.error=read_pmu(0x34,raw,2);if(scout_battery.error)return;

    scout_battery.millivolts=((raw[0]&31)<<8)|raw[1];scout_battery.sampled=now;
    /* AXP2101 fuel-gauge estimate, matching XPowersLib getBatteryPercent(). */
    scout_battery.percent=read_pmu(0xa4,&percent,1)==ESP_OK && percent<=100?percent:-1;
}
