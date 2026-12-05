/* SPDX-License-Identifier: GPL-3.0-or-later
 * Alerts: short spoken callouts with a confidence rating, per-type alert tones, Geiger clicks, the
 * screen-edge flash and the LED, all behind one sensitivity filter; BOOT snooze / ignore / mute;
 * the PWR key (display on/off, hold 3 s for power off); and the Settings > Alerts page.
 * Included by cyd_ui.h after the drawing helpers.
 */
#pragma once
#include "cyd_voice.h"

/* Without PSRAM, static data must end below the RF dump bank (sram_guard.ld): the alert tables
 * live in LP SRAM there. RTC_DATA is reloaded on every boot but a deep-sleep wake (never used). */
#if CONFIG_SPIRAM
#define SCOUT_ALERT_RAM
#else
#include "esp_attr.h"
#define SCOUT_ALERT_RAM RTC_DATA_ATTR
#endif
static bool scout_voice_on, scout_flash_on = true, scout_audio_ok, scout_muted;
static uint8_t scout_volume = 1, scout_sensitivity = 1;
#define SCOUT_HAS_BUZZER (CONFIG_CYD_C5_BUZZER_GPIO >= 0)
/* Vibration motor: Off, buzz on alert callouts, or callouts plus a short buzz per Geiger flash. Mute
 * leaves it on (it is the silent alert); dismiss and ignore stop it like the other alerts. */
enum { SCOUT_VIBE_OFF, SCOUT_VIBE_ALERTS, SCOUT_VIBE_GEIGER };
static uint8_t scout_vibe = SCOUT_VIBE_ALERTS, scout_vibe_level = 2;
#define SCOUT_HAS_VIBE (CONFIG_CYD_C5_VIBRATION_GPIO >= 0)
/* From the AMOLED watch: the Geiger click sound pack, and the callout style - Detailed (type and
 * confidence, "Analog F P V. Likely.") or Simple (the watch's plain lines, "Analog video signal detected."). */
static const char *const scout_pack_names[CYD_CLICK_PACKS] = {"Classic", "Cricket", "Scritch", "Warble", "Ticking"};
static uint8_t scout_pack, scout_simple_voice;
/* Voice repeat: Single = once per signal (and again when it comes closer); Continuous = again every
 * 10 s while it stays; Limited = again every scout_repeat_minutes[scout_repeat_min]. */
enum { SCOUT_REPEAT_SINGLE, SCOUT_REPEAT_CONTINUOUS, SCOUT_REPEAT_LIMITED };
static uint8_t scout_repeat, scout_repeat_min = 1;
static const uint8_t scout_repeat_minutes[] = {1, 2, 5, 10, 15};
#define SCOUT_REPEAT_MINUTES_COUNT (sizeof(scout_repeat_minutes) / sizeof(scout_repeat_minutes[0]))
#define SCOUT_CONTINUOUS_US 10000000LL
#define SCOUT_HAS_CLICK (CONFIG_CYD_C5_BUZZER_GPIO >= 0 || CYD_HAS_CODEC)
#define SCOUT_ALERT_FORGET_US 10000000LL   /* gone this long: the next detection is announced again */
#define SCOUT_SNOOZE_US (5 * 60 * 1000000LL)
#define SCOUT_TOAST_US 1500000LL
#define SCOUT_KINDS (CYD_SIGNAL_REMOTE_ID + 1)

/* Confidence: 0 nothing, then possible, likely, close proximity, contact imminent. */
enum { SCOUT_LEVEL_NONE, SCOUT_LEVEL_POSSIBLE, SCOUT_LEVEL_LIKELY, SCOUT_LEVEL_CLOSE, SCOUT_LEVEL_IMMINENT };
/* Sensitivity Low / Medium / High: the lowest confidence that still alerts. */
static const uint8_t scout_min_level[3] = {SCOUT_LEVEL_CLOSE, SCOUT_LEVEL_LIKELY, SCOUT_LEVEL_POSSIBLE};

static void scout_alert_save(const char *key, uint8_t value) {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("cyd", NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, key, value);
        if (err == ESP_OK) err = nvs_commit(nvs);
        nvs_close(nvs);
    }
    if (err != ESP_OK) printf("SCOUT %s save failed: %d\n", key, (int)err);
}

/* Buttons (27,38,54) and cards / panels (17,24,35) are the translucent colours. */
static void scout_apply_opacity(void) {
    cyd_translucent(CYD_RGB(27,38,54), CYD_RGB(17,24,35), scout_opacity_percent[scout_opacity] * 255u / 100u);
}
static void scout_cycle_opacity(void) {
    scout_opacity = (uint8_t)((scout_opacity + 1) % SCOUT_OPACITY_COUNT);
    scout_alert_save("opacity", scout_opacity);
    scout_apply_opacity();
    scout_menu_stale = true;
    scout.dirty = true;
}

static void scout_load_alerts(void) {
    scout_audio_ok = cyd_audio_init();
    uint8_t voice = 1, flash = 1, volume = 1, sensitivity = 1, muted = 0, repeat = 0, repeat_min = 1, opacity = 0, vibe = SCOUT_VIBE_ALERTS, vibe_level = 2, pack = 0, simple = 0;
    nvs_handle_t nvs;
    if (nvs_open("cyd", NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, "opacity", &opacity);
        nvs_get_u8(nvs, "repeat", &repeat);
        nvs_get_u8(nvs, "repeat_min", &repeat_min);
        nvs_get_u8(nvs, "voice", &voice);
        nvs_get_u8(nvs, "flash", &flash);
        nvs_get_u8(nvs, "volume", &volume);
        nvs_get_u8(nvs, "sensitivity", &sensitivity);
        nvs_get_u8(nvs, "mute", &muted);
        nvs_get_u8(nvs, "vibe", &vibe);
        nvs_get_u8(nvs, "vibe_level", &vibe_level);
        nvs_get_u8(nvs, "pack", &pack);
        nvs_get_u8(nvs, "voice_style", &simple);
        nvs_close(nvs);
    }
    scout_voice_on = voice && scout_audio_ok;
    scout_flash_on = flash != 0;
    scout_volume = volume < 3 ? volume : 1;
    scout_sensitivity = sensitivity < 3 ? sensitivity : 1;
    scout_muted = muted != 0;
    scout_opacity = opacity < SCOUT_OPACITY_COUNT ? opacity : 0;
    scout_apply_opacity();
    scout_repeat = repeat <= SCOUT_REPEAT_LIMITED ? repeat : SCOUT_REPEAT_SINGLE;
    scout_repeat_min = repeat_min < SCOUT_REPEAT_MINUTES_COUNT ? repeat_min : 1;
    scout_vibe = vibe <= SCOUT_VIBE_GEIGER ? vibe : SCOUT_VIBE_ALERTS;
    scout_vibe_level = vibe_level < 3 ? vibe_level : 2;
    scout_pack = pack < CYD_CLICK_PACKS ? pack : 0;
    scout_simple_voice = simple != 0;
    cyd_click_pack(scout_pack);
    cyd_vibrate_geiger(scout_vibe == SCOUT_VIBE_GEIGER);
    cyd_vibrate_level(scout_vibe_level);
    cyd_audio_volume(scout_volume);
    cyd_indicator_sound(scout_volume);
    cyd_indicator_enable(scout_led_on, scout_sound_on && !scout_muted);
}

/* ------------------------------------------------------- confidence */
/* The current detection of one kind: its identity (key; 0 = none) and confidence. Signal levels are
 * uncalibrated display scales (analog / digital: 0.01 dB over the band floor, control: dBFS, RID: dBm).
 * shortcut: thresholds picked from the indicator scales, not field-measured; tune with real flights. */
static unsigned scout_alert_level(unsigned kind, int64_t now, unsigned *key) {
    *key = 0;
    if (kind == CYD_SIGNAL_ANALOG) {
        if (scout.page == SCOUT_SCAN_PAGE) {
            const unsigned mode = scout.scan.mode;
            if (mode != FPV_HIT && mode != FPV_LOCK && mode != FPV_VERIFY) return SCOUT_LEVEL_NONE;
            *key = scout_current_channel().mhz;
            if (mode == FPV_VERIFY) return SCOUT_LEVEL_POSSIBLE;
            const bool sync = scout.scan.last_sync && now - scout.scan.last_sync < 1000000;
            if (mode != FPV_LOCK || !sync) return SCOUT_LEVEL_LIKELY;
            const int32_t strength = scout_rssi(now);
            const int lq = scout_lq();
            if (lq >= 80 && strength != INT32_MIN && strength >= 2500) return SCOUT_LEVEL_IMMINENT;
            if (lq >= 60 || (strength != INT32_MIN && strength >= 1500)) return SCOUT_LEVEL_CLOSE;
            return lq >= 0 && lq < 30 ? SCOUT_LEVEL_POSSIBLE : SCOUT_LEVEL_LIKELY;   /* weak link quality */
        }
        if (!scout.all.analog_at || now - scout.all.analog_at >= SCOUT_ALL_ANALOG_AGE_US) return SCOUT_LEVEL_NONE;
        *key = scout_channels[scout.all.analog_channel].mhz;   /* the menu sweep keeps no strength */
        return SCOUT_LEVEL_LIKELY;
    }
    if (kind == CYD_SIGNAL_DIGITAL) {
        const scout_rf_hit_t rf = scout.page == SCOUT_SCAN_PAGE ? scout.digital.shown : scout.all.digital.shown;
        if (!rf.kind || !rf.mhz) return SCOUT_LEVEL_NONE;
        *key = rf.mhz;
        if (rf.contrast >= 2800) return SCOUT_LEVEL_IMMINENT;
        if (rf.contrast >= 2000) return SCOUT_LEVEL_CLOSE;
        return rf.kind == SCOUT_RF_UNKNOWN ? SCOUT_LEVEL_POSSIBLE : SCOUT_LEVEL_LIKELY;
    }
    if (kind == CYD_SIGNAL_CONTROL) {
        const scout_control_t *c = &scout.control;
        int dbfs = INT32_MIN;
        if (c->elrs_hops >= 2 && now - c->elrs_at < 8000000) { *key |= 1; dbfs = c->elrs.dbfs; }
        if (c->dji_matches >= 2 && now - c->dji_at < 8000000) { *key |= 2; if (c->dji.dbfs > dbfs) dbfs = c->dji.dbfs; }
        if (!*key) return SCOUT_LEVEL_NONE;
        return dbfs >= -18 ? SCOUT_LEVEL_IMMINENT : dbfs >= -30 ? SCOUT_LEVEL_CLOSE :
               dbfs >= -55 ? SCOUT_LEVEL_LIKELY : SCOUT_LEVEL_POSSIBLE;
    }
    if (kind == CYD_SIGNAL_REMOTE_ID) {
        int best = INT32_MIN;
        for (unsigned i = 0; scout_rid && i < SCOUT_RID_CAPACITY; ++i) {
            const int64_t seen = scout_rid->aircraft[i].seen;
            if (!seen || now - seen >= SCOUT_RID_EXPIRY_US) continue;
            ++*key;   /* the key is the aircraft count */
            if (scout_rid->aircraft[i].packet.rssi > best) best = scout_rid->aircraft[i].packet.rssi;
        }
        if (!*key) return SCOUT_LEVEL_NONE;
        return best >= -55 ? SCOUT_LEVEL_IMMINENT : best >= -70 ? SCOUT_LEVEL_CLOSE :
               best >= -85 ? SCOUT_LEVEL_LIKELY : SCOUT_LEVEL_POSSIBLE;
    }
    return SCOUT_LEVEL_NONE;
}

/* Same signal? A digital centre wanders a few MHz between sweeps; for Remote ID (key = count)
 * a matching entry covers that many aircraft or fewer. */
static bool scout_alert_same(unsigned kind, unsigned key, unsigned other) {
    if (!key || !other) return false;
    if (kind == CYD_SIGNAL_DIGITAL) return (key > other ? key - other : other - key) <= 15;
    if (kind == CYD_SIGNAL_REMOTE_ID) return key <= other;
    return key == other;
}

/* ------------------------------------------------- snooze / ignore / mute */
static int64_t scout_snooze_until;
static SCOUT_ALERT_RAM unsigned scout_snooze_key[SCOUT_KINDS], scout_snooze_level[SCOUT_KINDS];
#define SCOUT_IGNORES 8
static SCOUT_ALERT_RAM struct { uint8_t kind; unsigned key; } scout_ignored[SCOUT_IGNORES];
static unsigned scout_ignore_next;
static unsigned scout_last_kind, scout_last_key;   /* the latest callout: what BOOT hold ignores */
static SCOUT_ALERT_RAM struct { unsigned key, level; int64_t seen, spoken; } scout_said[SCOUT_KINDS];   /* what each kind last called out */
static SCOUT_ALERT_RAM struct { unsigned key, level; int64_t at; } scout_settle[SCOUT_KINDS];   /* a callout waiting to firm up */
#define SCOUT_SETTLE_US 1500000LL

static bool scout_alert_allowed(unsigned kind, unsigned level, unsigned key, int64_t now) {
    if (!level || level < scout_min_level[scout_sensitivity]) return false;   /* mute is sound only: not here */
    /* A snooze covers what was on air when it was pressed; a new signal or a closer one still alerts. */
    if (now < scout_snooze_until && scout_alert_same(kind, key, scout_snooze_key[kind]) &&
        level <= scout_snooze_level[kind]) return false;
    for (unsigned i = 0; i < SCOUT_IGNORES; i++)
        if (scout_ignored[i].kind == kind && scout_alert_same(kind, key, scout_ignored[i].key)) return false;
    return true;
}

/* Called by scout_indicator_update: filtered signals neither click, flash nor light the LED. */
static void scout_alert_filter(unsigned hz[SCOUT_KINDS], int64_t now) {
    for (unsigned k = CYD_SIGNAL_ANALOG; k < SCOUT_KINDS; k++) {
        unsigned key;
        const unsigned level = scout_alert_level(k, now, &key);
        if (!scout_alert_allowed(k, level, key, now)) hz[k] = 0;
    }
}

/* --------------------------------------------------------- overlays */
static int64_t scout_toast_until;
#define SCOUT_PANEL CYD_RGB(17,24,35)
/* A centred panel: line1 in the accent colour, an optional line2, and with progress >= 0 a bar. */
static void scout_overlay(const char *line1, const char *line2, uint16_t accent, int progress_permille) {
    const int width = cyd_width(), height = cyd_height();
    const int w = width - 48, h = progress_permille >= 0 ? 74 : 48, x = 24, y = height / 2 - h / 2;
    scout_round(x,y,w,h,10,SCOUT_PANEL);
    scout_center(x,y+(line2 ? 6 : 15),w,line1,accent,SCOUT_PANEL);
    if (line2) scout_center(x,y+26,w,line2,CYD_RGB(238,243,250),SCOUT_PANEL);
    if (progress_permille >= 0) {
        cyd_fill(x+14,y+h-16,w-28,6,CYD_RGB(27,38,54));
        cyd_fill(x+14,y+h-16,(w-28)*progress_permille/1000,6,accent);
    }
}
/* Updates a drawn progress panel in place (only line2 and the bar's filled part): no flicker. */
static void scout_overlay_update(const char *line2, uint16_t accent, int progress_permille) {
    const int w = cyd_width() - 48, h = 74, x = 24, y = cyd_height() / 2 - h / 2;
    if (line2) scout_center(x,y+26,w,line2,CYD_RGB(238,243,250),SCOUT_PANEL);
    cyd_fill(x+14,y+h-16,(w-28)*progress_permille/1000,6,accent);
}
static void scout_toast(const char *text, uint16_t accent, int64_t now) {
    scout_overlay(text, NULL, accent, -1);
    scout_toast_until = now + SCOUT_TOAST_US;
}
static void scout_redraw_page(void) { scout_menu_stale = true; scout.dirty = true; }

static void scout_say(uint8_t clip) { if (scout_audio_ok) cyd_audio_say(&clip, 1); }

static void scout_dismiss(int64_t now) {
    cyd_audio_stop();
    if (now < scout_snooze_until) {
        /* Pressed again while dismissed: undo it, and call out what is on air once more. */
        scout_snooze_until = 0;
        memset(scout_said, 0, sizeof(scout_said));
        scout_say(CYD_VOICE_REACKNOWLEDGED);
        scout_toast("Alert Reacknowledged", CYD_RGB(255,192,96), now);
        return;
    }
    for (unsigned k = CYD_SIGNAL_ANALOG; k < SCOUT_KINDS; k++)
        scout_snooze_level[k] = scout_alert_level(k, now, &scout_snooze_key[k]);
    scout_snooze_until = now + SCOUT_SNOOZE_US;
    scout_say(CYD_VOICE_SNOOZED);
    scout_toast("Dismissed Alert", CYD_RGB(64,218,190), now);
}
static void scout_ignore_last(int64_t now) {
    cyd_audio_stop();
    if (scout_last_kind) {
        scout_ignored[scout_ignore_next].kind = (uint8_t)scout_last_kind;
        scout_ignored[scout_ignore_next].key = scout_last_key;
        scout_ignore_next = (scout_ignore_next + 1) % SCOUT_IGNORES;
        scout_say(CYD_VOICE_IGNORED);
        scout_toast("Alert Ignored", CYD_RGB(255,192,96), now);
    } else scout_toast("No alert to ignore", CYD_RGB(145,161,182), now);
}
/* Mute silences voice, tones and clicks; the screen flash and LED keep showing (dismiss stops those). */
static void scout_toggle_mute(int64_t now) {
    cyd_audio_stop();
    scout_muted = !scout_muted;
    scout_alert_save("mute", scout_muted);
    cyd_indicator_enable(scout_led_on, scout_sound_on && !scout_muted);
    scout_say(scout_muted ? CYD_VOICE_MUTED : CYD_VOICE_UNMUTED);   /* confirmation even when muting */
    scout_toast(scout_muted ? "Alerts Muted" : "Alerts On", scout_muted ? CYD_RGB(255,192,96) : CYD_RGB(64,218,190), now);
    if (scout.page == SCOUT_ALERTS) scout.dirty = true;
}

/* BOOT: press = mute / unmute (sound only), double press = dismiss / reacknowledge,
 * hold 0.8 s = ignore the last callout. A single press waits 0.4 s for a second one. */
static void scout_alert_buttons(bool boot, int64_t now) {
    static bool previous, held, pending;
    static int64_t down_at, up_at;
    if (boot && !previous) { down_at = now; held = false; }
    if (boot && !held && now - down_at >= 800000) { held = true; pending = false; scout_ignore_last(now); }
    if (!boot && previous && !held && now - down_at >= 30000) {
        if (pending) { pending = false; scout_dismiss(now); }
        else { pending = true; up_at = now; }
    }
    if (pending && !boot && now - up_at >= 400000) { pending = false; scout_toggle_mute(now); }
    previous = boot;
}

/* ------------------------------------------------------------- power */
/* PWR: press = screen off / on (scanning and alerts go on), hold = power-off countdown; at 3 s the
 * UI powers down (on battery the board's power switch also cuts the supply at about 3 s).
 * A press while off restarts at once. */
static bool scout_dark, scout_off;
static int64_t scout_alert_live_at;   /* the latest moment an alert was allowed through */
#define SCOUT_WAKE_WINDOW_US 30000000LL

#define SCOUT_SLAP_US 1500000LL
static void scout_dismiss(int64_t now);

/* Every touch passes through here. A tap reaches the page on release, at the spot it landed, so a
 * slap (palm or finger held 1.5 s anywhere) can mute / unmute without pressing what is under it.
 * Screen off: touches are ignored (pocket), except that while an alert is live (or for 30 s after)
 * a touch wakes the screen. A waking or slapping touch is swallowed until released. */
#define SCOUT_SWIPE_PX 50   /* a touch that moved this far is a swipe, not a tap */
#define SCOUT_SLAP_STILL_PX 30   /* a slap is a hold that stays put */
static bool scout_touch_gate(bool down, int *x, int *y) {
    static bool pressed, swallow, tap;
    static int64_t down_at;
    static int tap_x, tap_y, last_x, last_y, moved;
    const int64_t now = esp_timer_get_time();
    if (tap) { tap = false; return false; }   /* the tap's one-step press ends: the page sees a release */
    if (scout_dark) {
        if (down && !pressed && scout_alert_live_at && now - scout_alert_live_at < SCOUT_WAKE_WINDOW_US) {
            scout_dark = false;
            cyd_backlight(true);
            scout_redraw_page();
            swallow = true;
        }
        pressed = down;
        return false;
    }
    if (down && !pressed) {
        down_at = now; tap_x = last_x = *x; tap_y = last_y = *y; moved = 0;
        if (now < scout_touch_quiet_until) swallow = true;   /* lift-off bounce right after a page change */
    }
    if (down) {
        last_x = *x;
        last_y = *y;
        const int far = abs(last_x - tap_x) > abs(last_y - tap_y) ? abs(last_x - tap_x) : abs(last_y - tap_y);
        if (far > moved) moved = far;
    }
    const bool released = !down && pressed;
    pressed = down;
    if (swallow) { swallow = down; return false; }
    if (down && moved < SCOUT_SLAP_STILL_PX && now - down_at >= SCOUT_SLAP_US) {
        swallow = true;
        scout_toggle_mute(now);   /* slap: mute / unmute, on every page */
        return false;
    }
    if (!released) return false;
    const int dx = last_x - tap_x, dy = last_y - tap_y;
    if (abs(dx) >= SCOUT_SWIPE_PX && abs(dx) > abs(dy)) { scout_swipe = dx < 0 ? SCOUT_SWIPE_LEFT : SCOUT_SWIPE_RIGHT; return false; }
    if (abs(dy) >= SCOUT_SWIPE_PX) { scout_swipe = dy < 0 ? SCOUT_SWIPE_UP : SCOUT_SWIPE_DOWN; scout_swipe_dy = dy; return false; }
    *x = tap_x;
    *y = tap_y;
    tap = true;
    return true;
}

static void scout_power_down(void) {
    scout_say(CYD_VOICE_POWER_OFF);
    scout_overlay("Powering down", NULL, CYD_RGB(255,120,0), 1000);
    vTaskDelay(pdMS_TO_TICKS(1100));   /* let the callout finish */
    cyd_audio_stop();
    scout_rid_stop();
    cyd_indicator_signal(CYD_SIGNAL_NONE, 0);
    cyd_display_sleep(true);
    scout_off = true;
}

/* Returns true while powered down or counting down: the page then neither scans nor draws, so
 * nothing paints over the countdown panel. */
static bool scout_power_step(int64_t now) {
    static bool previous, held;
    static int64_t down_at;
    static int shown = -1;
    const bool key = cyd_power_key();
    const bool pressed = key && !previous, released = !key && previous;
    previous = key;
    if (scout_off) {
        if (pressed) esp_restart();
        return true;
    }
    if (pressed) { down_at = now; held = false; }
    if (key && now - down_at >= 600000) {
        const uint16_t orange = CYD_RGB(255,120,0);
        const int left = 3 - (int)((now - down_at) / 1000000);
        const int progress = (int)((now - down_at) * 1000 / 3000000);
        char count[32];
        snprintf(count, sizeof(count), "Release to cancel  %d", left);
        if (!held) {   /* first frame of the hold: wake the screen and draw the whole panel once */
            if (scout_dark) { cyd_backlight(true); scout_dark = false; }
            cyd_border(0, 0);
            scout_overlay("Powering off", count, orange, progress);
            held = true;
            shown = left;
        } else scout_overlay_update(left != shown ? count : NULL, orange, progress);
        shown = left;
        if (now - down_at >= 3000000) { scout_power_down(); shown = -1; return true; }
        return true;
    }
    if (released) {
        if (held) { shown = -1; scout_redraw_page(); }   /* cancelled */
        else if (now - down_at >= 30000) {
            scout_dark = !scout_dark;
            cyd_backlight(!scout_dark);
            if (!scout_dark) scout_redraw_page();
        }
    }
    return false;
}

/* ------------------------------------------------------------ voice */
static void scout_alert_voice(int64_t now) {
    static const uint8_t level_clip[] = {0, CYD_VOICE_POSSIBLE, CYD_VOICE_LIKELY, CYD_VOICE_CLOSE, CYD_VOICE_IMMINENT};
    for (unsigned k = CYD_SIGNAL_ANALOG; k < SCOUT_KINDS; k++) {
        unsigned key;
        const unsigned level = scout_alert_level(k, now, &key);
        if (!scout_alert_allowed(k, level, key, now)) {
            if (scout_said[k].key && now - scout_said[k].seen > SCOUT_ALERT_FORGET_US) scout_said[k].key = 0;
            continue;
        }
        const bool same = scout_alert_same(k, key, scout_said[k].key);   /* Remote ID: fewer aircraft is not news */
        scout_said[k].seen = now;
        scout_alert_live_at = now;
        if (same && key < scout_said[k].key) scout_said[k].key = key;   /* so the count climbing back is */
        /* Repeat setting: the same signal is called out again, at its current confidence, once the
         * interval since its last callout has passed. */
        const int64_t repeat_us = scout_repeat == SCOUT_REPEAT_CONTINUOUS ? SCOUT_CONTINUOUS_US :
                                  scout_repeat == SCOUT_REPEAT_LIMITED ? scout_repeat_minutes[scout_repeat_min] * 60000000LL : 0;
        const bool repeat = same && repeat_us && now - scout_said[k].spoken >= repeat_us;
        /* Announce a new signal, or the same one coming closer; never a fade (no chatter). */
        if (same && level <= scout_said[k].level && !repeat) { scout_settle[k].at = 0; continue; }
        /* Settle first: a signal usually firms up within a second (hit, then lock), so wait and call
         * it out once at the highest confidence reached; "contact imminent" and repeats go out at once. */
        if (!scout_settle[k].at || !scout_alert_same(k, key, scout_settle[k].key)) {
            scout_settle[k].at = now;
            scout_settle[k].key = key;
            scout_settle[k].level = level;
        }
        if (level > scout_settle[k].level) scout_settle[k].level = level;
        if (!repeat && scout_settle[k].level < SCOUT_LEVEL_IMMINENT && now - scout_settle[k].at < SCOUT_SETTLE_US) continue;
        const unsigned said_level = repeat && level < scout_settle[k].level ? level : scout_settle[k].level;
        scout_settle[k].at = 0;
        scout_said[k].key = key;
        scout_said[k].level = said_level;
        scout_said[k].spoken = now;
        scout_last_kind = k;
        scout_last_key = key;
        if (scout_vibe != SCOUT_VIBE_OFF) {   /* more and longer pulses the closer it is; not muted */
            static const uint8_t pulses[] = {0, 1, 1, 2, 3};
            cyd_vibrate(pulses[said_level], said_level >= SCOUT_LEVEL_IMMINENT ? 350 : 220);
        }
        if (!scout_voice_on || scout_muted) continue;
        uint8_t clips[5];
        unsigned n = 0;
        clips[n++] = (uint8_t)CYD_AUDIO_TONE(k);
        if (scout_simple_voice) {   /* the watch's lines: what it is, no confidence */
            static const uint8_t simple[] = {0, CYD_VOICE_SIMPLE_ANALOG, CYD_VOICE_SIMPLE_DIGITAL,
                                             CYD_VOICE_SIMPLE_CONTROL, CYD_VOICE_SIMPLE_REMOTE};
            clips[n++] = simple[k];
            cyd_audio_say(clips, n);
            continue;
        }
        if (k == CYD_SIGNAL_ANALOG) clips[n++] = CYD_VOICE_ANALOG;
        else if (k == CYD_SIGNAL_DIGITAL) {
            const scout_rf_hit_t rf = scout.page == SCOUT_SCAN_PAGE ? scout.digital.shown : scout.all.digital.shown;
            clips[n++] = rf.kind == SCOUT_RF_O4 ? CYD_VOICE_DJI_O4 : rf.kind == SCOUT_RF_AVATAR ? CYD_VOICE_AVATAR : CYD_VOICE_DIGITAL;
        } else if (k == CYD_SIGNAL_CONTROL) {
            if (key & 1) clips[n++] = CYD_VOICE_ELRS;
            if (key & 2) clips[n++] = CYD_VOICE_DJI_CONTROL;
        } else clips[n++] = CYD_VOICE_REMOTE_ID;
        clips[n++] = level_clip[said_level];
        cyd_audio_say(clips, n);
    }
}

/* ------------------------------------------------------- edge flash */
/* Each Geiger flash lights the screen edges in its signal colour and fades over ~0.3 s
 * (in steps, to keep display traffic low). */
static void scout_alert_flash(int64_t now) {
    unsigned strength = 0;
    cyd_signal_t kind = CYD_SIGNAL_NONE;
    /* Not over video that reaches the screen edges (full screen, landscape preview): every video row
     * would cover the flash and send it again, which flickers. */
    const bool edge_video = scout.page == SCOUT_SCAN_PAGE &&
                            (scout_full_view || (scout.video_live && SCOUT_VIDEO_X < 18));
    if (scout_flash_on && !scout_dark && !edge_video) {
        int64_t at;
        kind = cyd_indicator_last_flash(&at);
        const int64_t age = now - at;
        strength = !at || !kind ? 0 : age < 90000 ? 220 : age < 180000 ? 140 : age < 300000 ? 70 : 0;
    }
    static const uint16_t colours[] = {0, CYD_RGB(255,210,0), CYD_RGB(255,120,0), CYD_RGB(0,230,90), CYD_RGB(40,110,255)};
    cyd_border(colours[kind <= CYD_SIGNAL_REMOTE_ID ? kind : 0], strength);
}

/* Battery warnings (the watch's): "Battery low" at 15 % and below, every 5 minutes; "Battery critical"
 * at 5 % and below, every minute. Not while charging. A toast always; the voice unless off or muted. */
static void scout_battery_warn(int64_t now) {
    static int64_t next_at;
    static unsigned last_level;
    int percent;
    bool charging;
    if (!cyd_battery(now, &percent, &charging) || charging) { last_level = 0; return; }
    const unsigned level = percent <= 5 ? 2 : percent <= 15 ? 1 : 0;
    if (level == last_level && now < next_at) return;
    last_level = level;
    if (!level) return;
    next_at = now + (level == 2 ? 60 : 300) * 1000000LL;
    scout_toast(level == 2 ? "Battery critical" : "Battery low", level == 2 ? CYD_RGB(255,70,60) : CYD_RGB(255,192,96), now);
    if (scout_voice_on && !scout_muted) scout_say(level == 2 ? CYD_VOICE_BATTERY_CRITICAL : CYD_VOICE_BATTERY_LOW);
}

static void scout_alerts_step(int64_t now) {
    if (scout_toast_until && now >= scout_toast_until) { scout_toast_until = 0; scout_redraw_page(); }
    if (scout.page != SCOUT_BENCH) scout_alert_voice(now);
    scout_alert_flash(now);
    scout_battery_warn(now);
}

/* ------------------------------------------------------ settings page */
/* Rows a board cannot use are left out. Switching a setting never plays it: Test alerts does. */
enum { SCOUT_ALERT_VOICE, SCOUT_ALERT_REPEAT, SCOUT_ALERT_REPEAT_MIN, SCOUT_ALERT_CLICKS, SCOUT_ALERT_FLASH,
       SCOUT_ALERT_LED, SCOUT_ALERT_VOLUME, SCOUT_ALERT_VIBE, SCOUT_ALERT_VIBE_LEVEL, SCOUT_ALERT_PACK, SCOUT_ALERT_STYLE, SCOUT_ALERT_SENSITIVITY, SCOUT_ALERT_TEST, SCOUT_ALERT_MORE,
       SCOUT_ALERT_MAX_ROWS };
#define SCOUT_ALERT_MIN_PITCH 28   /* more rows than fit at this pitch: the list goes over pages ("More") */
static unsigned scout_alert_page, scout_alert_pages = 1;
#define SCOUT_ALERT_Y 42
/* Rows share the height under the title: up to 36 px apart, closer when a board shows many. */
static int scout_alert_pitch(unsigned count) {
    const int fit = (cyd_height() - SCOUT_ALERT_Y - 2) / (int)count;
    return fit < 36 ? fit : 36;
}
#define SCOUT_ALERT_H(pitch) ((pitch) - 4)

static unsigned scout_alert_rows(uint8_t rows[SCOUT_ALERT_MAX_ROWS]) {
    uint8_t all[SCOUT_ALERT_MAX_ROWS];
    unsigned n = 0;
    if (scout_audio_ok) rows[n++] = SCOUT_ALERT_VOICE;
    if (scout_audio_ok) rows[n++] = SCOUT_ALERT_REPEAT;
    if (scout_audio_ok && scout_repeat == SCOUT_REPEAT_LIMITED) rows[n++] = SCOUT_ALERT_REPEAT_MIN;
    if (scout_audio_ok) rows[n++] = SCOUT_ALERT_STYLE;
    if (SCOUT_HAS_CLICK) rows[n++] = SCOUT_ALERT_CLICKS;
    if (SCOUT_HAS_CLICK) rows[n++] = SCOUT_ALERT_PACK;
    if (cyd_frame_ready()) rows[n++] = SCOUT_ALERT_FLASH;
    if (CYD_PIN_LED >= 0) rows[n++] = SCOUT_ALERT_LED;
    if (scout_audio_ok || SCOUT_HAS_BUZZER) rows[n++] = SCOUT_ALERT_VOLUME;
    if (SCOUT_HAS_VIBE) rows[n++] = SCOUT_ALERT_VIBE;
    if (SCOUT_HAS_VIBE && scout_vibe != SCOUT_VIBE_OFF) rows[n++] = SCOUT_ALERT_VIBE_LEVEL;
    rows[n++] = SCOUT_ALERT_SENSITIVITY;
    rows[n++] = SCOUT_ALERT_TEST;
    const unsigned fit = (unsigned)((cyd_height() - SCOUT_ALERT_Y - 2) / SCOUT_ALERT_MIN_PITCH);
    if (n <= fit) { scout_alert_pages = 1; scout_alert_page = 0; return n; }
    /* Paged: each page shows fit - 1 rows and the More row. */
    memcpy(all, rows, n);
    const unsigned per = fit - 1;
    scout_alert_pages = (n + per - 1) / per;
    scout_alert_page %= scout_alert_pages;
    unsigned count = 0;
    for (unsigned i = scout_alert_page * per; i < n && count < per; i++) rows[count++] = all[i];
    rows[count++] = SCOUT_ALERT_MORE;
    return count;
}

static void scout_draw_alerts(void) {
    const int width = cyd_width(), card_w = width - 32;
    const uint16_t bg = CYD_RGB(10,14,20), button = CYD_RGB(27,38,54);
    const uint16_t white = CYD_RGB(238,243,250), muted = CYD_RGB(145,161,182), teal = CYD_RGB(64,218,190);
    static const char *const volumes[] = {"Low", "Medium", "High"};
    static const char *const sensitivities[] = {"Low", "Medium", "High"};
    static const char *const vibes[] = {"Off", "Alerts", "+ Geiger"};
    const bool buffered = scout_wallpaper_visible() && cyd_frame_begin();
    const char *state = scout_muted ? "MUTED" : "";
    const scout_bg_label_t title[] = {
        {SCOUT_TITLE_X,8,"Alerts",white,CYD_FONT_TITLE},
        {width-16-cyd_label_width(state,CYD_FONT_SMALL),14,state,CYD_RGB(255,192,96),CYD_FONT_SMALL},
    };
    scout_background(0,cyd_height(),bg,title,2);
    scout_back_button(button,white);
    static const char *const repeats[] = {"Single", "Continuous", "Limited"};
    uint8_t rows[SCOUT_ALERT_MAX_ROWS];
    const unsigned count = scout_alert_rows(rows);
    const int pitch = scout_alert_pitch(count), row_h = SCOUT_ALERT_H(pitch);
    for (unsigned i = 0; i < count; i++) {
        const int y = SCOUT_ALERT_Y + (int)i * pitch, text_y = y + (row_h - 16) / 2;
        scout_round(16,y,card_w,row_h,row_h < 26 ? 7 : 9,button);
        const char *name = "", *value = "";
        char minutes[12];
        bool on = false;
        switch (rows[i]) {
        case SCOUT_ALERT_VOICE: name = "Voice"; on = scout_voice_on; value = on ? "On" : "Off"; break;
        case SCOUT_ALERT_REPEAT: name = "Voice repeat"; on = true; value = repeats[scout_repeat]; break;
        case SCOUT_ALERT_REPEAT_MIN:
            snprintf(minutes, sizeof(minutes), "%u min", scout_repeat_minutes[scout_repeat_min]);
            name = "Repeat every"; on = true; value = minutes;
            break;
        case SCOUT_ALERT_CLICKS: name = "Geiger clicks"; on = scout_sound_on; value = on ? "On" : "Off"; break;
        case SCOUT_ALERT_PACK: name = "Click sound"; on = true; value = scout_pack_names[scout_pack]; break;
        case SCOUT_ALERT_STYLE: name = "Callout style"; on = true; value = scout_simple_voice ? "Simple" : "Detailed"; break;
        case SCOUT_ALERT_FLASH: name = "Screen flash"; on = scout_flash_on; value = on ? "On" : "Off"; break;
        case SCOUT_ALERT_LED: name = "LED"; on = scout_led_on; value = on ? "On" : "Off"; break;
        case SCOUT_ALERT_VOLUME: name = "Volume"; on = true; value = volumes[scout_volume]; break;
        case SCOUT_ALERT_VIBE: name = "Vibration"; on = scout_vibe != SCOUT_VIBE_OFF; value = vibes[scout_vibe]; break;
        case SCOUT_ALERT_VIBE_LEVEL: name = "Vibration level"; on = true; value = volumes[scout_vibe_level]; break;
        case SCOUT_ALERT_SENSITIVITY: name = "Sensitivity"; on = true; value = sensitivities[scout_sensitivity]; break;
        case SCOUT_ALERT_TEST: scout_center(16,text_y,card_w,"Test alerts",white,button); continue;
        case SCOUT_ALERT_MORE: {
            char more[16];
            snprintf(more, sizeof(more), "More  %u/%u", scout_alert_page + 1, scout_alert_pages);
            scout_center(16,text_y,card_w,more,CYD_RGB(64,218,190),button);
            continue;
        }
        }
        cyd_label(28,text_y,name,muted,button,CYD_FONT_UI);
        cyd_label(16+card_w-12-cyd_label_width(value,CYD_FONT_UI),text_y,value,on ? teal : muted,button,CYD_FONT_UI);
    }
    if (buffered) cyd_frame_end(0,0);
    scout.dirty = false;
}

static void scout_set_indicator(bool sound, bool value) {
    scout_alert_save(sound ? "sound" : "led", value);
    if (sound) scout_sound_on = value; else scout_led_on = value;
    cyd_indicator_enable(scout_led_on, scout_sound_on && !scout_muted);
}

static void scout_alerts_input(int x, int y) {
    if (x >= 8 && x < 66 && y >= 6 && y < 34) { scout_open_page(SCOUT_SETTINGS); scout.dirty = true; return; }
    if (x < 16 || x >= cyd_width() - 16 || y < SCOUT_ALERT_Y) return;
    uint8_t rows[SCOUT_ALERT_MAX_ROWS];
    const unsigned count = scout_alert_rows(rows);
    const int pitch = scout_alert_pitch(count);
    const unsigned row = (unsigned)((y - SCOUT_ALERT_Y) / pitch);
    if (row >= count || (y - SCOUT_ALERT_Y) % pitch >= SCOUT_ALERT_H(pitch)) return;
    switch (rows[row]) {
    case SCOUT_ALERT_VOICE:
        scout_voice_on = !scout_voice_on;
        scout_alert_save("voice", scout_voice_on);
        if (!scout_voice_on) cyd_audio_stop();
        break;
    case SCOUT_ALERT_REPEAT:
        scout_repeat = (uint8_t)((scout_repeat + 1) % 3);
        scout_alert_save("repeat", scout_repeat);
        break;
    case SCOUT_ALERT_REPEAT_MIN:
        scout_repeat_min = (uint8_t)((scout_repeat_min + 1) % SCOUT_REPEAT_MINUTES_COUNT);
        scout_alert_save("repeat_min", scout_repeat_min);
        break;
    case SCOUT_ALERT_CLICKS: scout_set_indicator(true, !scout_sound_on); break;
    case SCOUT_ALERT_MORE: scout_alert_page++; break;
    case SCOUT_ALERT_PACK:
        scout_pack = (uint8_t)((scout_pack + 1) % CYD_CLICK_PACKS);
        scout_alert_save("pack", scout_pack);
        cyd_click_pack(scout_pack);
        break;
    case SCOUT_ALERT_STYLE:
        scout_simple_voice = !scout_simple_voice;
        scout_alert_save("voice_style", scout_simple_voice);
        break;
    case SCOUT_ALERT_FLASH: scout_flash_on = !scout_flash_on; scout_alert_save("flash", scout_flash_on); break;
    case SCOUT_ALERT_LED: scout_set_indicator(false, !scout_led_on); break;
    case SCOUT_ALERT_VOLUME:
        scout_volume = (uint8_t)((scout_volume + 1) % 3);
        scout_alert_save("volume", scout_volume);
        cyd_audio_volume(scout_volume);
        cyd_indicator_sound(scout_volume);
        break;
    case SCOUT_ALERT_VIBE:
        scout_vibe = (uint8_t)((scout_vibe + 1) % 3);
        scout_alert_save("vibe", scout_vibe);
        cyd_vibrate_geiger(scout_vibe == SCOUT_VIBE_GEIGER);
        break;
    case SCOUT_ALERT_VIBE_LEVEL:
        scout_vibe_level = (uint8_t)((scout_vibe_level + 1) % 3);
        scout_alert_save("vibe_level", scout_vibe_level);
        cyd_vibrate_level(scout_vibe_level);
        break;
    case SCOUT_ALERT_SENSITIVITY:
        scout_sensitivity = (uint8_t)((scout_sensitivity + 1) % 3);
        scout_alert_save("sensitivity", scout_sensitivity);
        break;
    case SCOUT_ALERT_TEST: {
        /* The phrase, each kind's tone in turn, then the four colours with clicks on LED and screen edge. */
        const uint8_t clips[] = {CYD_VOICE_VOICE_TEST, CYD_AUDIO_TONE(1), CYD_AUDIO_TONE(2), CYD_AUDIO_TONE(3), CYD_AUDIO_TONE(4)};
        if (scout_audio_ok && scout_voice_on) cyd_audio_say(clips, sizeof(clips));
        cyd_indicator_test();
        if (scout_vibe != SCOUT_VIBE_OFF) cyd_vibrate(3, 220);
        break;
    }
    }
    scout.dirty = true;
}

/* -------------------------------------------------------- settings hub */
#ifndef CONFIG_CYD_C5_TOUCH
#define CONFIG_CYD_C5_TOUCH 0   /* Kconfig leaves a disabled bool undefined */
#endif
/* Settings: six tiles - the four signal types (their own settings and calibration), Display, and
 * the Signal Calibration page, plus a full-width row to the Alerts page (also on the menu). */
#define SCOUT_HUB_TILE_H(height) (((height) - 42 - 18 - 12) / 4)
static uint8_t scout_settings_kind = CYD_SIGNAL_ANALOG;   /* the signal type SCOUT_SIGNAL_SETTINGS shows */
static const char *const scout_kind_names[] = {"", "Analog", "Digital", "Control links", "Remote ID"};
static const uint16_t scout_kind_colours[] = {0, CYD_RGB(255,210,0), CYD_RGB(255,120,0), CYD_RGB(0,230,90), CYD_RGB(40,110,255)};

/* A list page: title, Back, and full-width rows (name left, value right; a NULL value = a button). */
typedef struct { const char *name, *value; bool on; } scout_row_t;
static void scout_draw_rows(const char *title, const scout_row_t *rows, unsigned count) {
    const int width = cyd_width(), card_w = width - 32;
    const uint16_t bg = CYD_RGB(10,14,20), button = CYD_RGB(27,38,54);
    const uint16_t white = CYD_RGB(238,243,250), muted = CYD_RGB(145,161,182), teal = CYD_RGB(64,218,190);
    const bool buffered = scout_wallpaper_visible() && cyd_frame_begin();
    const scout_bg_label_t heading[] = {{SCOUT_TITLE_X,8,title,white,CYD_FONT_TITLE}};
    scout_background(0,cyd_height(),bg,heading,1);
    scout_back_button(button,white);
    const int pitch = scout_alert_pitch(count), row_h = SCOUT_ALERT_H(pitch);
    for (unsigned i = 0; i < count; i++) {
        const int y = SCOUT_ALERT_Y + (int)i * pitch, text_y = y + (row_h - 16) / 2;
        scout_round(16,y,card_w,row_h,row_h < 26 ? 7 : 9,button);
        if (!rows[i].value) { scout_center(16,text_y,card_w,rows[i].name,white,button); continue; }
        cyd_label(28,text_y,rows[i].name,muted,button,CYD_FONT_UI);
        cyd_label(16+card_w-12-cyd_label_width(rows[i].value,CYD_FONT_UI),text_y,rows[i].value,
                  rows[i].on ? teal : muted,button,CYD_FONT_UI);
    }
    if (buffered) cyd_frame_end(0,0);
    scout.dirty = false;
}
static int scout_row_hit(int x, int y, unsigned count) {
    if (x < 16 || x >= cyd_width() - 16 || y < SCOUT_ALERT_Y) return -1;
    const int pitch = scout_alert_pitch(count), row = (y - SCOUT_ALERT_Y) / pitch;
    return row < (int)count && (y - SCOUT_ALERT_Y) % pitch < SCOUT_ALERT_H(pitch) ? row : -1;
}

/* Display rows; the list depends on the board (SD wallpapers, touch calibration). */
enum { SCOUT_DISP_ORIENTATION, SCOUT_DISP_FLIP, SCOUT_DISP_WALLPAPER, SCOUT_DISP_NEXT_IMAGE, SCOUT_DISP_OPACITY,
       SCOUT_DISP_START, SCOUT_DISP_TOUCH_CAL, SCOUT_DISP_ROWS };
static unsigned scout_display_rows(uint8_t rows[SCOUT_DISP_ROWS]) {
    unsigned n = 0;
    rows[n++] = SCOUT_DISP_ORIENTATION;
    rows[n++] = SCOUT_DISP_FLIP;
    rows[n++] = SCOUT_DISP_WALLPAPER;
    if (CONFIG_CYD_C5_TOUCH) rows[n++] = SCOUT_DISP_NEXT_IMAGE;   /* wallpapers from the SD card */
    if (cyd_frame_ready()) rows[n++] = SCOUT_DISP_OPACITY;
    rows[n++] = SCOUT_DISP_START;
    if (CONFIG_CYD_C5_TOUCH && !CYD_TOUCH_I2C) rows[n++] = SCOUT_DISP_TOUCH_CAL;
    return n;
}

static void scout_draw_settings_page(void) {
    if (scout.page == SCOUT_DISPLAY) {
        static const char *const modes[] = {"Main", "All", "Off"};
        char opacity[8];
        snprintf(opacity, sizeof(opacity), "%u%%", scout_opacity_percent[scout_opacity]);
        uint8_t ids[SCOUT_DISP_ROWS];
        scout_row_t rows[SCOUT_DISP_ROWS];
        const unsigned count = scout_display_rows(ids);
        for (unsigned i = 0; i < count; i++) {
            switch (ids[i]) {
            case SCOUT_DISP_ORIENTATION: rows[i] = (scout_row_t){"Orientation", cyd_landscape() ? "Landscape" : "Portrait", true}; break;
            case SCOUT_DISP_FLIP: rows[i] = (scout_row_t){"Flip 180", cyd_flipped() ? "On" : "Off", cyd_flipped()}; break;
            case SCOUT_DISP_WALLPAPER: rows[i] = (scout_row_t){"Wallpaper", modes[cyd_wallpaper_mode()], true}; break;
            case SCOUT_DISP_NEXT_IMAGE: rows[i] = (scout_row_t){"Next wallpaper image", NULL, false}; break;
            case SCOUT_DISP_OPACITY: rows[i] = (scout_row_t){"Button opacity", opacity, true}; break;
            case SCOUT_DISP_START: rows[i] = (scout_row_t){"Start page", scout_start_pages[scout.start_page].label, true}; break;
            case SCOUT_DISP_TOUCH_CAL: rows[i] = (scout_row_t){"Calibrate touch", NULL, false}; break;
            }
        }
        scout_draw_rows("Display", rows, count);
        return;
    }
    if (scout.page == SCOUT_SIGNAL_SETTINGS) {
        char calibrate[32];
        snprintf(calibrate, sizeof(calibrate), "Calibrate %s", scout_kind_names[scout_settings_kind]);
        scout_row_t rows[2];
        unsigned n = 0;
        if (scout_settings_kind == CYD_SIGNAL_ANALOG)
            rows[n++] = (scout_row_t){"Auto rescan", scout.auto_rescan ? "On" : "Off", scout.auto_rescan};
        rows[n++] = (scout_row_t){calibrate, NULL, false};
        scout_draw_rows(scout_kind_names[scout_settings_kind], rows, n);
        return;
    }
    /* The hub: 2 x 3 tiles and a full-width Alerts & Sound row. Signal types carry their colour bar, the rest an icon. */
    const int width = cyd_width(), height = cyd_height();
    const uint16_t bg = CYD_RGB(10,14,20), button = CYD_RGB(27,38,54), white = CYD_RGB(238,243,250);
    const bool buffered = scout_wallpaper_visible() && cyd_frame_begin();
    const scout_bg_label_t heading[] = {{SCOUT_TITLE_X,8,"Settings",white,CYD_FONT_TITLE}};
    scout_background(0,height,bg,heading,1);
    scout_back_button(button,white);
    static const char *const labels[] = {"Analog", "Digital", "Control", "Remote ID", "Display", "Calibration",
                                         "Alerts & Sound"};
    const int tile_w = (width - 40) / 2, tile_h = SCOUT_HUB_TILE_H(height);
    for (int i = 0; i < 7; i++) {
        const int x = 16 + (i % 2) * (tile_w + 8), y = 42 + (i / 2) * (tile_h + 6), w = i == 6 ? width - 32 : tile_w;
        scout_round(x,y,w,tile_h,10,button);
        if (i < 4) cyd_fill(x + 10, y + tile_h / 2 - 11, 5, 22, scout_kind_colours[i + 1]);
        else scout_icon(i == 4 ? SCOUT_ICON_COMPOSITE : i == 5 ? SCOUT_ICON_SETTINGS : SCOUT_ICON_ALERTS,
                        x + 10, y + tile_h / 2 - 7, CYD_RGB(64,218,190));
        cyd_label(x + 24 + (w - 24 - cyd_label_width(labels[i],CYD_FONT_UI)) / 2, y + tile_h / 2 - 8,
                  labels[i], white, button, CYD_FONT_UI);
    }
    if (buffered) cyd_frame_end(0,0);
    scout.dirty = false;
}

static void scout_settings_input(int x, int y) {
    if (x >= 8 && x < 66 && y >= 6 && y < 34) {   /* Back: sub-pages to Settings, Settings to the menu */
        scout_open_page(scout.page == SCOUT_SETTINGS ? SCOUT_MENU : SCOUT_SETTINGS);
        scout.dirty = true;
        return;
    }
    if (scout.page == SCOUT_DISPLAY) {
        uint8_t ids[SCOUT_DISP_ROWS];
        const unsigned count = scout_display_rows(ids);
        const int row = scout_row_hit(x, y, count);
        if (row < 0) return;
        switch (ids[row]) {
        case SCOUT_DISP_ORIENTATION: scout_apply_orientation(!cyd_landscape(), cyd_flipped()); break;
        case SCOUT_DISP_FLIP: scout_apply_orientation(cyd_landscape(), !cyd_flipped()); break;
        case SCOUT_DISP_WALLPAPER: scout_navigation_action(SCOUT_NAV_WALLPAPER_MODE); break;
        case SCOUT_DISP_NEXT_IMAGE: scout_navigation_action(SCOUT_NAV_WALLPAPER); break;
        case SCOUT_DISP_OPACITY: scout_cycle_opacity(); break;
        case SCOUT_DISP_START: scout_navigation_action(SCOUT_NAV_START_PAGE); break;
        case SCOUT_DISP_TOUCH_CAL: scout_navigation_action(SCOUT_NAV_CALIBRATE); break;
        }
        scout.dirty = true;
        return;
    }
    if (scout.page == SCOUT_SIGNAL_SETTINGS) {
        const bool analog = scout_settings_kind == CYD_SIGNAL_ANALOG;
        const int row = scout_row_hit(x, y, analog ? 2 : 1);
        if (row < 0) return;
        if (analog && row == 0) scout_toggle_rescan();
        else {
            scout_open_page(SCOUT_SIGNAL_CAL);
            scout_cal_select(SCOUT_CAL_ANALOG + scout_settings_kind - CYD_SIGNAL_ANALOG);
        }
        scout.dirty = true;
        return;
    }
    const int width = cyd_width(), tile_w = (width - 40) / 2, tile_h = SCOUT_HUB_TILE_H(cyd_height());
    if (x < 16 || x >= width - 16 || y < 42) return;
    const int col = (x - 16) / (tile_w + 8), row = (y - 42) / (tile_h + 6);
    if (row > 3 || (y - 42) % (tile_h + 6) >= tile_h) return;
    if (row == 3) { scout_open_page(SCOUT_ALERTS); scout.dirty = true; return; }   /* full-width Alerts & Sound */
    if (col > 1 || (x - 16) % (tile_w + 8) >= tile_w) return;
    const int tile = row * 2 + col;
    if (tile < 4) { scout_settings_kind = (uint8_t)(CYD_SIGNAL_ANALOG + tile); scout_open_page(SCOUT_SIGNAL_SETTINGS); }
    else if (tile == 4) scout_open_page(SCOUT_DISPLAY);
    else scout_open_page(SCOUT_SIGNAL_CAL);
    scout.dirty = true;
}
