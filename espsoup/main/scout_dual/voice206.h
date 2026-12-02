/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
extern bool scout_voice_enabled;
extern unsigned scout_voice_played,scout_voice_dropped;
void scout_voice_enable(bool enabled);
void scout_voice_test(void);
void scout_voice_poll(int64_t now,int mv,bool valid,bool paired,bool online,bool analog,bool digital,bool control,bool remote);
