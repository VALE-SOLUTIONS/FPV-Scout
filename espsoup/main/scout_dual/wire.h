/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define SCOUT_BINS 120
#define SCOUT_WIRE_BYTES 144
#define SCOUT_MISSING (-128)
#define SCOUT_REMOTE_TIMEOUT_US 2000000LL
typedef struct {
    uint32_t sequence, sweep_us, errors;
    uint16_t low, high;
    int8_t level[SCOUT_BINS];
} scout_sweep_t;
typedef struct { uint8_t bytes[SCOUT_WIRE_BYTES]; unsigned used; } scout_parser_t;

static inline uint32_t scout_crc32(const uint8_t *p, unsigned n) {
    uint32_t crc = UINT32_MAX;
    while (n--) {
        crc ^= *p++;
        for (unsigned j = 0; j < 8; j++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
static inline void scout_put32(uint8_t *p, uint32_t v) {
    for (unsigned j = 0; j < 4; j++) p[j] = (uint8_t)(v >> (8*j));
}
static inline uint32_t scout_get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static inline void scout_encode(const scout_sweep_t *s, uint8_t *p) {
    memcpy(p, "S5C1", 4);
    scout_put32(p+4, s->sequence); scout_put32(p+8, s->sweep_us); scout_put32(p+12, s->errors);
    p[16] = s->low; p[17] = s->low>>8; p[18] = s->high; p[19] = s->high>>8;
    memcpy(p+20, s->level, SCOUT_BINS);
    scout_put32(p+140, scout_crc32(p, 140));
}
static inline bool scout_decode(const uint8_t *p, scout_sweep_t *s) {
    if (memcmp(p, "S5C1", 4) || scout_get32(p+140) != scout_crc32(p, 140)) return false;
    if ((p[16] | (unsigned)p[17]<<8) != 5362 || (p[18] | (unsigned)p[19]<<8) != 5945) return false;
    for (unsigned i = 0; i < SCOUT_BINS; i++) {
        int value = (int8_t)p[20+i];
        if (value != SCOUT_MISSING && (value < -120 || value > 0)) return false;
    }
    s->sequence = scout_get32(p+4); s->sweep_us = scout_get32(p+8); s->errors = scout_get32(p+12);
    s->low = 5362; s->high = 5945; memcpy(s->level, p+20, SCOUT_BINS);
    return true;
}
/* Shift on corruption so a good packet immediately following a truncated one survives. */
static inline bool scout_parse(scout_parser_t *p, uint8_t byte, scout_sweep_t *s) {
    p->bytes[p->used++] = byte;
    for (;;) {
        unsigned prefix = p->used < 4 ? p->used : 4;
        if (!memcmp(p->bytes, "S5C1", prefix)) break;
        memmove(p->bytes, p->bytes+1, --p->used);
    }
    if (p->used < SCOUT_WIRE_BYTES) return false;
    if (scout_decode(p->bytes, s)) { p->used = 0; return true; }
    memmove(p->bytes, p->bytes+1, --p->used);
    return false;
}
static inline bool scout_remote_live(int64_t now, int64_t received_at) {
    return received_at > 0 && now >= received_at && now - received_at < SCOUT_REMOTE_TIMEOUT_US;
}
static inline unsigned scout_bin(unsigned khz, unsigned low, unsigned high) {
    return (uint64_t)(khz - low*1000u) * SCOUT_BINS / ((high-low)*1000u + 1u);
}
static inline unsigned scout_bin_mhz(const scout_sweep_t *s, unsigned bin) {
    return s->low + ((2*bin+1)*(s->high-s->low) + SCOUT_BINS)/(2*SCOUT_BINS);
}
static inline int scout_peak(const scout_sweep_t *s) {
    int best = -1;
    for (unsigned i = 0; i < SCOUT_BINS; i++)
        if (s->level[i] != SCOUT_MISSING && (best < 0 || s->level[i] > s->level[best])) best = (int)i;
    return best;
}
