/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "driver/i2c_master.h"
#include <stdint.h>
void board206_init(i2c_master_dev_handle_t *touch);
void board206_blit(unsigned y,unsigned rows,const uint16_t *pixels);
i2c_master_dev_handle_t board206_device(unsigned address);
