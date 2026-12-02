/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {int millivolts,error;int64_t sampled;int percent;} scout_battery_t;
extern scout_battery_t scout_battery;
void scout_battery_init(void);
void scout_battery_poll(int64_t now);
static inline bool scout_battery_valid(const scout_battery_t *b,int64_t now) {
    return !b->error && b->sampled>0 && now>=b->sampled && now-b->sampled<5000000 && b->millivolts>=2500 && b->millivolts<=4400;
}
