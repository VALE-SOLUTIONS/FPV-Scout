/* SPDX-License-Identifier: GPL-3.0-or-later
 * Board internals shared inside the cyd_c5 component (not part of the public API). */
#pragma once
#include <stdbool.h>
#include "cyd_c5.h"
#if CYD_TOUCH_I2C
#include "driver/i2c_master.h"
/* The board I2C bus (touch, expander, codec); NULL until cyd_init has run. */
extern i2c_master_bus_handle_t cyd_i2c_bus;
/* TCA9554 P0: the NS4150B speaker amplifier (P1, the touch reset, stays released). */
void cyd_speaker_amp(bool on);
#endif
