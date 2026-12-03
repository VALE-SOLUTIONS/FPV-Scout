/*
 * Continuous RF capture: C6/C61 bank rotation and C3 live-bank reads.
 *
 * The ADC dump engine writes IQ pairs at a ring index that advances
 * continuously (mod 16384) into whichever of the SRAM banks is selected.
 * Switching the selected bank while the engine runs therefore splits the
 * sample stream into gapless "units", one per bank visit. The scheme follows
 * h0m3us3r/eSpDR capture.c, reduced to one core and three banks:
 *
 *   - while the writer fills bank b, bank b+1 gets sentinel words where the
 *     next unit is predicted to start and to end;
 *   - once THRESHOLD pairs are in bank b, the writer is moved to bank b+1;
 *   - the exact first and last pair of the finished unit are located by
 *     binary search over the sentinel windows, and each unit's first pair
 *     must equal the previous unit's end, which proves the stream gapless.
 *
 * Between polls the CPU runs short work slices (individual FFT stages) on units
 * already finished, so the switch latency is bounded by one slice. When the
 * processing falls behind, the unfinished rest of the oldest unit is
 * abandoned instead of stalling the ring (counted in `abandoned`).
 *
 * Bank-rotation targets keep interrupts disabled for the run: no FreeRTOS tick, no Wi-Fi
 * ISR, no driver. Output goes straight into the USB Serial/JTAG FIFO from a
 * RAM queue; a full queue drops whole frames (counted, never blocks).
 * Those targets require CONFIG_ESP_INT_WDT=n. C3 masks interrupts only
 * for copying one FFT window, and yields during processing.
 */
#include "ring_capture.h"
#include "spectrum.h"
#include "spectrum_stats.h"
#include "sdkconfig.h"

#include <math.h>
#include <string.h>
#include <stddef.h>

#include "dsps_fft2r.h"
/* esp-dsp aes3 FFT with the sum-branch bias corrected (s3_fft_rnd.S). */
extern int16_t *dsps_fft_w_table_sc16;
int s3_fft2r_sc16_rnd(int16_t *data, int N, int16_t *w);
int s3_fft2r_sc16_rnd_stage(int16_t *data, int N, int16_t *w, unsigned stage);
#define S3_FFT_STAGE(buf, n, stage) ((void)0) /* Unused: other cores use scalar_work. */
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ring_io.h"
#include "soc/soc.h"
#include "esp_heap_caps.h"

#define RING_HOT   /* hot-path placement hook: no special section on these chips */
#define RING_MASK (RING_PAIRS - 1u)
#define THRESHOLD RING_THRESHOLD
#define SENTINEL 0xA5C33C5Au
#define START_GUARD 1024u
#define END_GUARD 2048u
#define LATE_LIMIT 800u
#define UNIT0_END_GUARD 1024u /* unit 0: whole bank is sentinel, stay clear of its start */
#define MIN_PAIRS THRESHOLD
#define MAX_PAIRS (THRESHOLD + LATE_LIMIT + 64u)
#define NOT_FOUND 0xffffffffu

#if CONFIG_IDF_TARGET_ESP32C3
#define DUMP_CTRL_REG 0x60033d5cu
#define DUMP_WRITE_INDEX_REG 0x60033d60u
#define DUMP_CONFIG_REG 0x60033d90u
#define DUMP_BANK_SELECT_REG 0x600c1020u
#define DUMP_CTRL_RUN 0x80000000u
#define DUMP_CTRL_CIRCULAR 0x00024000u
#define DUMP_CONFIG_IQ 0x000c2040u
#else
#define DUMP_CTRL_REG 0x600a9004u
#define DUMP_WRITE_INDEX_REG 0x600a9008u
#if CONFIG_IDF_TARGET_ESP32C6
#define DUMP_CONFIG_REG 0x600a9014u
#else
#define DUMP_CONFIG_REG 0x600a9018u
#endif
#define DUMP_BANK_SELECT_REG 0x60095004u
#define DUMP_CTRL_RUN 0x80000000u
#define DUMP_CTRL_CIRCULAR 0x00024000u
#if CONFIG_IDF_TARGET_ESP32C6
#define DUMP_CONFIG_IQ ((1u<<6)|(2u<<12)|(3u<<18))
#else
#define DUMP_CONFIG_IQ (24u|(25u<<6)|(26u<<12)|(27u<<18)|(1u<<24))
#endif
#endif

static inline void select_banks(uint32_t saved, unsigned mask) {
    #if CONFIG_IDF_TARGET_ESP32C6
    REG_WRITE(DUMP_BANK_SELECT_REG,(saved & ~0x10f00u)|(mask<<9));
#else
    REG_WRITE(DUMP_BANK_SELECT_REG,(saved & ~0x11f00u)|(mask<<10));
#endif
    __asm__ volatile("fence rw,rw" ::: "memory");
    (void)REG_READ(DUMP_BANK_SELECT_REG);
}

_Static_assert(RING_BANK_BASE + RING_BANKS * RING_BANK_STRIDE == RING_BANK_END, "bank map");
_Static_assert(START_GUARD + THRESHOLD <= RING_PAIRS, "start window overlaps");
_Static_assert(END_GUARD + THRESHOLD <= RING_PAIRS, "end window overlaps unit start");
_Static_assert(2u * LATE_LIMIT + 64u < END_GUARD && LATE_LIMIT + 64u < START_GUARD, "guards");

static inline uint32_t *bank_ptr(unsigned b) {
    return (uint32_t *)(RING_BANK_BASE + b * RING_BANK_STRIDE);
}
const uint32_t *ring_capture_bank(unsigned b) { return bank_ptr(b); }

unsigned ring_capture_rate_hz(unsigned rate) {
    #if CONFIG_IDF_TARGET_ESP32C61 || CONFIG_IDF_TARGET_ESP32C6
    const unsigned rates[]={80000000,40000000,20000000,10000000,8000000,4000000};
    return rate<6?rates[rate]:0;
#else
    return rate == 6 ? 16000000u : rate == 1 ? 40000000u : 80000000u;
#endif
}
static uint32_t rate_bits(unsigned rate) {
    #if CONFIG_IDF_TARGET_ESP32C61 || CONFIG_IDF_TARGET_ESP32C6
    return 0;
#else
    return rate == 6 ? (1u << 16) : rate == 1 ? (1u << 15) : 0;
#endif
}
static unsigned cycles_per_pair(unsigned rate) { /* 240 MHz CPU */
    return CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ*1000000u/ring_capture_rate_hz(rate);
}

/* ---- sentinel windows ------------------------------------------------- */

/* Fills ring indices [at, at+count) of bank b with sentinels, wrapping.
 * 128-bit PIE stores (from eSpDR capture.c, 0BSD): at 80 Msps the scalar
 * loop was too slow to prepare 7 k words before the next switch. */
RING_HOT static void fill_sentinels(unsigned b, unsigned at, unsigned count) {
    at &= RING_MASK;
    while (count) {
        unsigned n = RING_PAIRS - at;
        if (n > count) n = count;
        uint32_t *p = bank_ptr(b) + at;
        unsigned head = (-at) & 3u;
        if (head > n) head = n;
        for (unsigned i = 0; i < head; i++) *p++ = SENTINEL;
        unsigned vectors = 0;
        for (unsigned i = head + vectors * 4; i < n; i++) *p++ = SENTINEL;
        count -= n;
        at = 0;
    }
    __asm__ volatile("fence rw,rw" ::: "memory");
}

/* First written pair in [origin, origin+guard), which holds sentinels up to
 * the unit start and data from there on. */
RING_HOT static uint32_t find_first(unsigned b, unsigned origin, unsigned guard) {
    const uint32_t *p = bank_ptr(b);
    if (p[origin & RING_MASK] != SENTINEL) return NOT_FOUND; /* started early */
    if (p[(origin + guard - 1) & RING_MASK] == SENTINEL) return NOT_FOUND;
    unsigned lo = 0, hi = guard - 1;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (p[(origin + mid) & RING_MASK] == SENTINEL) lo = mid + 1;
        else hi = mid;
    }
    return (origin + lo) & RING_MASK;
}

/* One past the last written pair in [origin, origin+guard), searching from
 * the write index seen before the switch. */
RING_HOT static uint32_t find_end(unsigned b, unsigned origin, unsigned write_index, unsigned guard) {
    const uint32_t *p = bank_ptr(b);
    unsigned lo = (write_index - origin) & RING_MASK;
    if (lo >= guard || p[(origin + guard - 1) & RING_MASK] != SENTINEL) return NOT_FOUND;
    unsigned hi = guard - 1;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (p[(origin + mid) & RING_MASK] == SENTINEL) hi = mid;
        else lo = mid + 1;
    }
    return (origin + lo) & RING_MASK;
}

/* ---- USB Serial/JTAG output queue ------------------------------------- */

#define TXQ_SIZE 2048u
static uint8_t txq[TXQ_SIZE];
static uint32_t txq_head, txq_tail; /* free-running byte counters */
_Static_assert((TXQ_SIZE & (TXQ_SIZE - 1u)) == 0, "queue size");

RING_HOT static bool txq_push(const void *data, size_t n) {
    if (TXQ_SIZE - (txq_head - txq_tail) < n) return false;
    const uint8_t *s = data;
    uint32_t off = txq_head & (TXQ_SIZE - 1u), first = TXQ_SIZE - off;
    if (first > n) first = n;
    memcpy(txq + off, s, first);
    memcpy(txq, s + first, n - first);
    txq_head += n;
    return true;
}

/* At most one 64-byte packet per call, never waits. */
RING_HOT static void txq_pump(void) {
    uint32_t used = *(volatile uint32_t *)&txq_head - txq_tail; /* core 1 pushes too */
    if (!used) return;
    uint32_t off = txq_tail % TXQ_SIZE, n = TXQ_SIZE - off;
    if (n > used) n = used;
    if (n > 64) n = 64;
    int written = ring_write(txq + off,n);
    if (written > 0) txq_tail += (uint32_t)written;
}

RING_HOT static bool host_input(void) {
    if (!ring_input_available()) return false;
    uint8_t b;
    for (unsigned k = 0; k < 64 && ring_input_available(); k++) {
        if (ring_read_byte(&b) == 1 && b == '\n') break;
    }
    return true;
}

/* ---- spectrum reduction ------------------------------------------------ */

#define SPEC_MAGIC 0x31435053u /* "SPC1" */
#define CHUNK 128u              /* elements per accumulation / emission slice */
#define UNPACK_CHUNK 512u       /* copy RF input before its bank is reused */

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t frame;      /* frame sequence number */
    uint64_t pair_index; /* stream index of the first pair (gapless clock) */
    uint32_t pairs;      /* stream pairs this frame spans */
    uint16_t ffts;       /* FFTs merged into this frame */
    uint8_t flags;       /* bit0 max-hold, bit1 work abandoned, bit2 frames dropped before */
    uint8_t gain;        /* bits 20..27 of the frame's first IQ word */
    uint16_t drops;      /* cumulative dropped frames, saturating */
    uint8_t nfft_log2;   /* frame carries 1 << nfft_log2 bin codes */
    uint8_t db_step;     /* bin code = 10*log10(power) * db_step */
} spec_header_t;
_Static_assert(sizeof(spec_header_t) == 28, "SPEC header layout");

static int16_t window_q15[RING_SPEC_NFFT_MAX];
static int16_t fft_buf[2 * RING_SPEC_NFFT_MAX] __attribute__((aligned(16)));
/* Indexed by FFT output slot (bit-reversed order); emit maps slot -> bin.
 * mean: float power sum; max-hold: uint32 power per FFT slot (same storage). */
static float accum_buf[1][RING_SPEC_NFFT_MAX];
static float *accum = accum_buf[0];
static uint16_t bin_of[RING_SPEC_NFFT_MAX]; /* FFT output slot -> natural-order bin */
static uint8_t frame_out[sizeof(spec_header_t) + RING_SPEC_NFFT_MAX + 4];
static unsigned spec_n, spec_log2;        /* FFT size of the current run */

static void log_tables_init(void);
static bool dsp_ready;
void ring_capture_init(void) {
    if (dsp_ready) return;
    dsp_ready = spectrum_fft_init();
    log_tables_init();
}

bool ring_capture_valid_nfft(unsigned n) { return n <= RING_SPEC_NFFT_MAX && (n >= 256 && !(n & (n - 1))); }

/* Hann window and bit-reversal bin map for FFT size n; outside the timed run.
 * Scaling is independent of n: IQ10 << 6 in, the int16 FFT divides by n. */
static void spec_setup(unsigned n) {
    if (n == spec_n) return;
    unsigned log2n = 0;
    while ((1u << log2n) < n) log2n++;
    for (unsigned i = 0; i < n; i++) {
        window_q15[i] = (int16_t)lrintf(32767.0f * 0.5f * (1.0f - cosf(2.0f * (float)M_PI * i / n)));
        unsigned r = 0;
        for (unsigned bit = 0; bit < log2n; bit++) r |= ((i >> bit) & 1u) << (log2n - 1 - bit);
        bin_of[i] = (uint16_t)r;
    }
    spec_n = n;
    spec_log2 = log2n;
}

/* dB coding without float math: code = 6.0206*log2(v) + 0.5 (0.5 dB steps),
 * taken from the IEEE-754 bits of v: exponent table + 7-bit mantissa table,
 * both in 1/16 code units. Max error 0.09 code (0.05 dB), better than the
 * former polynomial fast_log2. A mean frame divides by the FFT count, which in
 * the log domain is a constant offset per frame. */
static int16_t log_e_q4[256], log_m_q4[128];
static void log_tables_init(void) {
    for (unsigned e = 0; e < 256; e++) log_e_q4[e] = (int16_t)lrintf(16.0f * 6.0206f * ((float)e - 127.0f)) + 8;
    for (unsigned m = 0; m < 128; m++)
        log_m_q4[m] = (int16_t)lrintf(16.0f * 6.0206f * log2f(1.0f + ((float)m + 0.5f) / 128.0f));
}


/* Block pipeline, one slice per call so the ring is polled in between:
 * unpack (UNPACK_CHUNK samples, needs the bank) -> FFT (one stage) ->
 * accumulate (CHUNK bins). Frame closure waits for a complete transform;
 * only unpacking reads the RF bank. */
IRAM_ATTR static void spec_unpack(const uint32_t *p, unsigned at, unsigned from, unsigned to) {
    for (unsigned i = from; i < to; i++) {
        uint32_t w = p[(at + i) & RING_MASK];
        int32_t I = (int32_t)(w << 22) >> 22, Q = (int32_t)(w << 12) >> 22;
        fft_buf[2 * i] = (int16_t)((I * window_q15[i]) >> 9);     /* IQ10 << 6 */
        fft_buf[2 * i + 1] = (int16_t)((Q * window_q15[i]) >> 9);
    }
}

/* Updated only by the DSP owner (core 1 also processes assisted blocks). */
static spectrum_dc_t dc;
IRAM_ATTR static void dc_track(int16_t *x) {spectrum_dc_apply(&dc,x,spec_n);}
IRAM_ATTR static void spec_remove_dc(void) {dc_track(fft_buf);}

IRAM_ATTR static void spec_accumulate(bool max_hold, unsigned from, unsigned to) {
    const int16_t *x = fft_buf + 2 * from;
    if (max_hold) {
        uint32_t *pk = (uint32_t *)accum;
        for (unsigned k = from; k < to; k++, x += 2) {
            int32_t re = x[0], im = x[1];
            uint32_t power = (uint32_t)(re * re) + (uint32_t)(im * im); /* <= 2^31 */
            if (power > pk[k]) pk[k] = power;
        }
    } else {
        for (unsigned k = from; k < to; k++, x += 2) {
            int32_t re = x[0], im = x[1];
            accum[k] += (float)((uint32_t)(re * re) + (uint32_t)(im * im));
        }
    }
}

/* ---- run ---------------------------------------------------------------- */

typedef struct {
    bool pending;
    uint32_t first, count, next_block, blocks;
    uint64_t index;
    uint8_t gain;
} work_t;

enum { BLK_IDLE, BLK_UNPACK, BLK_FFT, BLK_ACCUM };

static struct {
    const ring_config_t *cfg;
    ring_result_t *res;
    work_t work[RING_BANKS];
    unsigned fifo[RING_BANKS], fifo_len; /* banks with pending work, oldest first */
    /* frame being accumulated */
    unsigned frame_units, frame_ffts;
    uint32_t frame_pairs;
    uint64_t frame_index;
    uint8_t frame_gain, frame_flags;
    bool dropped;
    /* block in flight */
    unsigned phase, pos, blk_bank, fft_stage;
    uint32_t blk_at;
    /* frame emission in progress (has priority over new accumulation) */
    bool emitting;
    int64_t last_ok;  /* last frame accepted by the output queue */
    unsigned emit_pos;
    uint32_t emit_crc;
    int32_t emit_off_q4; /* mean: 16*6.0206*log2(ffts), max-hold: 0 */
    spec_header_t emit_h;
} st;


static spectrum_stats_t scalar_stats;
static void scalar_telemetry(unsigned cycles,bool complete) {
    scalar_stats.busy+=cycles;
    if(st.cfg->stats && complete)
        spectrum_stats_emit(&scalar_stats,spec_n,ring_capture_rate_hz(st.cfg->rate),st.res->ffts,
                            st.res->abandoned,st.res->drops,st.res->late_max,
                            (txq_head-txq_tail)*1000u/TXQ_SIZE,txq_push);
}
#include "ring_scalar.h"

/* Close the accumulating frame; its bins are encoded by emit_chunk(). */
static void emit_chunk(void);
RING_HOT static void frame_close(void) {
    while (st.emitting) emit_chunk(); /* rare: previous frame not yet out */
    ring_result_t *r = st.res;
    if (!st.frame_ffts) {
        r->drops++;
        st.dropped = true;
        st.frame_units = st.frame_pairs = st.frame_flags = 0;
        return;
    }
    st.emit_h = (spec_header_t){
        .magic = SPEC_MAGIC, .frame = r->frames + r->drops, .pair_index = st.frame_index,
        .pairs = st.frame_pairs, .ffts = (uint16_t)st.frame_ffts,
        .flags = (uint8_t)((st.cfg->max_hold ? 1 : 0) | st.frame_flags | (st.dropped ? 4 : 0)),
        .gain = st.frame_gain, .drops = (uint16_t)(r->drops > 65535 ? 65535 : r->drops),
        .nfft_log2 = (uint8_t)spec_log2, .db_step = 2,
    };
    st.emit_off_q4 = (st.cfg->max_hold || st.frame_ffts < 2) ? 0
                   : (int32_t)lrintf(16.0f * 6.0206f * log2f((float)st.frame_ffts));
    st.emit_pos = 0;
    memcpy(frame_out, &st.emit_h, sizeof(spec_header_t));
    st.emit_crc = esp_rom_crc32_le(0, frame_out, sizeof(spec_header_t));
    st.emitting = true;
    st.frame_units = st.frame_ffts = st.frame_pairs = 0;
    st.frame_flags = 0;
}

RING_HOT static void emit_chunk(void) {
    uint8_t *o = frame_out + sizeof(spec_header_t);
    unsigned end = st.emit_pos + CHUNK < spec_n ? st.emit_pos + CHUNK : spec_n;
    const int32_t off = st.emit_off_q4;
    uint32_t *a = (uint32_t *)accum; /* slot order; float bits (mean) or uint32 (max) */
    const bool max_hold = st.cfg->max_hold;
    for (unsigned k = st.emit_pos; k < end; k++) {
        unsigned slot = bin_of[k];
        uint32_t u = a[slot];
        if (max_hold) {
            union { float f; uint32_t i; } cv = {(float)u};
            u = cv.i;
        }
        int32_t c = ((int32_t)log_e_q4[(u >> 23) & 255u] + log_m_q4[(u >> 16) & 127u] - off) >> 4;
        o[k] = c <= 0 ? 0 : c >= 255 ? 255 : (uint8_t)c;
        a[slot] = 0;
    }
    st.emit_crc = esp_rom_crc32_le(st.emit_crc, o + st.emit_pos, end - st.emit_pos);
    st.emit_pos = end;
    if (end < spec_n) return;
    size_t len = sizeof(spec_header_t) + spec_n;
    memcpy(frame_out + len, &st.emit_crc, 4);
    ring_result_t *r = st.res;
    if (txq_push(frame_out, len + 4)) {
        st.last_ok = esp_timer_get_time();
        r->frames++;
        st.dropped = false;
    } else {
        r->drops++;
        st.dropped = true;
    }
    st.emitting = false;
}

/* Retire a bank before RF reuses it. Once unpacking is complete the FFT owns
 * its input copy, so it can finish after retirement. Defer frame closure until
 * that FFT commits; never mix a partial transform into a later frame. */
RING_HOT static void unit_done(void) {
    unsigned b = st.fifo[0];
    work_t *w = &st.work[b];
    if (w->next_block < w->blocks) {
        st.res->abandoned += (w->blocks - w->next_block + st.cfg->stride - 1) / st.cfg->stride;
        st.frame_flags |= 2;
    }
    if (st.phase == BLK_UNPACK && st.blk_bank == b) {
        st.phase = BLK_IDLE;
        st.res->abandoned++;
        st.frame_flags |= 2;
    }
    w->pending = false;
    for (unsigned i = 1; i < st.fifo_len; i++) st.fifo[i - 1] = st.fifo[i];
    st.fifo_len--;
    if (!st.frame_units) {
        st.frame_index = w->index;
        st.frame_gain = w->gain;
    }
    st.frame_pairs += w->count;
    /* close only with at least one FFT (or after 4x upf units without one) */
    if (++st.frame_units >= st.cfg->units_per_frame && st.phase == BLK_IDLE &&
        (st.frame_ffts || st.frame_units >= 4u * st.cfg->units_per_frame))
        frame_close();
}


/* Bank b is about to be overwritten: drop whatever work it still holds. */
RING_HOT static void release_bank(unsigned b) {
    if(scalar.phase==3 && scalar.bank==b){scalar.phase=0;st.res->abandoned++;}
    st.work[b].pending=false;
    (void)b;
}

/* One work slice; returns false when there is nothing to do. */
RING_HOT static bool work_slice(void) {
    uint32_t t0 = esp_cpu_get_cycle_count();
    if (st.emitting) {
        emit_chunk();
    } else if (st.phase == BLK_FFT) {
        S3_FFT_STAGE(fft_buf, spec_n, st.fft_stage);
        if (++st.fft_stage == spec_log2) {
            spec_remove_dc();
            st.phase = BLK_ACCUM;
            st.pos = 0;
        }
    } else if (st.phase == BLK_ACCUM) {
        /* Accumulate in slices; frame closure waits for the complete FFT. */
        unsigned end = st.pos + CHUNK < spec_n ? st.pos + CHUNK : spec_n;
        spec_accumulate(st.cfg->max_hold, st.pos, end);
        st.pos = end;
        if (end == spec_n) {
            st.phase = BLK_IDLE;
            st.frame_ffts++;
            st.res->ffts++;
            if (st.frame_units >= st.cfg->units_per_frame) frame_close();
        }
    } else if (st.phase == BLK_UNPACK) {
        unsigned end = st.pos + UNPACK_CHUNK < spec_n ? st.pos + UNPACK_CHUNK : spec_n;
        spec_unpack(bank_ptr(st.blk_bank), st.blk_at, st.pos, end);
        st.pos = end;
        if (end == spec_n) {st.phase = BLK_FFT;st.fft_stage = 0;}
    } else {
        if (!st.fifo_len) return false;
        unsigned b = st.fifo[0];
        work_t *w = &st.work[b];
        if (w->next_block >= w->blocks) {
            unit_done();
        } else {
            st.blk_bank = b;
            st.blk_at = w->first + (w->next_block << spec_log2);
            w->next_block += st.cfg->stride;
            st.phase = BLK_UNPACK;
            st.pos = 0;
        }
    }
    uint32_t dt = esp_cpu_get_cycle_count() - t0;
    if (dt > st.res->work_max) st.res->work_max = dt;
    return true;
}



RING_HOT static void fail(ring_result_t *r, ring_status_t code, uint32_t detail) {
    if (!r->status) {
        r->status = code;
        r->detail = detail;
    }
}

#if CONFIG_IDF_TARGET_ESP32C3
/* C3 exposes the live RF SRAM to the CPU. Copy a window safely behind the
 * writer; FFT work uses the copy and cannot be overwritten by RF. */
static void live_ring_run(const ring_config_t *cfg, ring_result_t *r) {
    uint32_t owner=REG_READ(DUMP_BANK_SELECT_REG);
    REG_WRITE(DUMP_CTRL_REG,0);REG_WRITE(DUMP_CONFIG_REG,DUMP_CONFIG_IQ);
    REG_WRITE(DUMP_BANK_SELECT_REG,(owner&~7u)|2u|8u);
    REG_WRITE(DUMP_CTRL_REG,DUMP_CTRL_CIRCULAR|DUMP_CTRL_RUN);
    unsigned previous=REG_READ(DUMP_WRITE_INDEX_REG)&RING_MASK;
    uint64_t total=0;
    int64_t start=esp_timer_get_time(),last_poll=start,last_yield=start;st.last_ok=start;
    for(;;) {
        /* Only the sample copy is critical. Interrupts and the scheduler run
         * throughout the FFT, preserving both watchdog protections. */
        unsigned irq=portSET_INTERRUPT_MASK_FROM_ISR();
        int64_t now=esp_timer_get_time();
        unsigned current=REG_READ(DUMP_WRITE_INDEX_REG)&RING_MASK;
        uint64_t delta=(current-previous)&RING_MASK;
        uint64_t estimated=(uint64_t)(now-last_poll)*80u;
        if(estimated>delta+RING_PAIRS/2)delta+=((estimated-delta+RING_PAIRS/2)/RING_PAIRS)*RING_PAIRS;
        total+=delta;previous=current;last_poll=now;
        if(cfg->mode==RING_MODE_SPEC && !scalar.phase && total>spec_n+512) {
            unsigned before=esp_cpu_get_cycle_count();
            scalar_accept(0,(current-spec_n-512)&RING_MASK,total-spec_n-512);
            while(scalar.phase==3)scalar_work();
            unsigned copy_cycles=esp_cpu_get_cycle_count()-before;
            if(copy_cycles>(RING_PAIRS-spec_n-512)*cycles_per_pair(0)){
                scalar.phase=0;fail(r,RING_FAIL_AGE,copy_cycles);
            }
            r->units++;
        }
        portCLEAR_INTERRUPT_MASK_FROM_ISR(irq);
        if(r->status || (cfg->duration_ms && now-start >= (int64_t)cfg->duration_ms*1000))break;
        if(burst_serial_stop_requested()){r->stopped_by_host=true;break;}
        if(!cfg->duration_ms && now-st.last_ok>2000000){r->stopped_by_host=true;break;}
        scalar_work();txq_pump();
        if(now-last_yield>=10000){vTaskDelay(1);last_yield=now;}
    }
    REG_WRITE(DUMP_CTRL_REG,0);REG_WRITE(DUMP_BANK_SELECT_REG,owner);
    r->elapsed_us=esp_timer_get_time()-start;r->pairs=total;
    while(scalar_work())txq_pump();
    int64_t deadline=esp_timer_get_time()+500000;
    while(txq_head!=txq_tail && esp_timer_get_time()<deadline){txq_pump();vTaskDelay(1);}
}
#endif


/* Run-loop hooks: one core, so a finished bank is simply released. */
#define LD_C0(dt) ((void)(dt))
static inline void reclaim_bank(bool dual, unsigned b) { (void)dual; release_bank(b); }
static inline bool bank_idle(bool dual, unsigned b) { (void)dual; return !st.work[b].pending; }

RING_HOT void ring_capture_run(const ring_config_t *cfg, ring_result_t *r) {
    memset(r, 0, sizeof(*r));
    memset(&st, 0, sizeof(st));
    memset(&scalar,0,sizeof(scalar));
    st.cfg = cfg;
    st.res = r;
    txq_head = txq_tail = 0;
    const bool spec = cfg->mode == RING_MODE_SPEC;
    const bool capture = cfg->mode == RING_MODE_CAPTURE;
    const bool iq = false;
    if ((!ring_capture_rate_hz(cfg->rate)) ||
        (capture && (cfg->capture_units < 1 || cfg->capture_units > RING_BANKS)) ||
        (spec && (!dsp_ready || !ring_capture_valid_nfft(cfg->nfft) || !cfg->stride || !cfg->units_per_frame))) {
        fail(r, RING_FAIL_ARG, 0);
        return;
    }
    if (spec) spec_setup(cfg->nfft);
    dc = (spectrum_dc_t){0};
    spectrum_stats_init(&scalar_stats);
    memset(accum_buf, 0, sizeof(accum_buf));
    accum = accum_buf[0];

    #if CONFIG_IDF_TARGET_ESP32C3
    live_ring_run(cfg,r);return;
    #endif
    const unsigned cpp = cycles_per_pair(cfg->rate);
    const uint32_t max_age = (RING_PAIRS - 128u) * cpp;
    const uint32_t settle = 16u * cpp;
    const uint32_t ctrl = DUMP_CTRL_CIRCULAR | rate_bits(cfg->rate);
    const int64_t duration_us = (int64_t)cfg->duration_ms * 1000;
    const uint32_t bank_sel_saved = REG_READ(DUMP_BANK_SELECT_REG);
    uint32_t start_probe[RING_BANKS] = {0}, end_probe[RING_BANKS] = {0};

    for (unsigned b = 0; b < RING_BANKS; b++) fill_sentinels(b, 0, RING_PAIRS);

    const bool dual = false;
    uint32_t stride_phase = 0; /* first block of the next unit on the stride grid */
    dc = (spectrum_dc_t){0};
    unsigned irq = portSET_INTERRUPT_MASK_FROM_ISR();
    REG_WRITE(DUMP_CTRL_REG, 0);
    REG_WRITE(DUMP_CONFIG_REG, DUMP_CONFIG_IQ);
#if CONFIG_IDF_TARGET_ESP32C61 || CONFIG_IDF_TARGET_ESP32C6
#if CONFIG_IDF_TARGET_ESP32C6
    REG_WRITE(0x600a9804,0xffffffffu);REG_WRITE(0x600a9814,0x7ffffu);REG_WRITE(0x600a980c,0xffffffffu);
    REG_WRITE(DUMP_WRITE_INDEX_REG,(REG_READ(DUMP_WRITE_INDEX_REG)&~0x00078000u)|(15u<<15));
#else
    REG_WRITE(0x600a900cu,0);
    REG_WRITE(0x600a9c04u,0xffffffffu);
    REG_SET_BIT(0x600a0800u,4);
    REG_CLR_BIT(0x600a20b4u,1);
    REG_WRITE(DUMP_WRITE_INDEX_REG,(REG_READ(DUMP_WRITE_INDEX_REG)&~0x00fe0000u)|(15u<<17)|(cfg->rate<<21));
#endif
    REG_WRITE(DUMP_CTRL_REG, ctrl|(1u<<18));
#endif
    REG_WRITE(DUMP_CTRL_REG, ctrl);
    select_banks(bank_sel_saved,1u);
    int64_t t_start = esp_timer_get_time();
    st.last_ok = t_start;
    REG_WRITE(DUMP_CTRL_REG, ctrl | DUMP_CTRL_RUN);
    uint32_t epoch = esp_cpu_get_cycle_count();
    const uint32_t w0 = REG_READ(DUMP_WRITE_INDEX_REG) & RING_MASK;

    /* Unit 0 starts near w0; its exact start is found after the switch. */
    uint32_t expected = (w0 - 256u) & RING_MASK; /* poll reference for unit 0 */
    uint64_t index = 0;
    unsigned b = 0;
    bool prepared = false;

    for (unsigned unit = 0;; unit++) {
        const unsigned next = (b + 1) % RING_BANKS;
        const bool need_next = !capture || unit + 1 < cfg->capture_units;

        /* 1. Poll, doing work slices and output between polls. The stop
         *    decision is made mid-unit so nothing but the index read sits
         *    between the threshold and the bank write. */
        uint32_t write_index, written;
        bool stop = !need_next, stop_checked = false;
        for (;;) {
            write_index = REG_READ(DUMP_WRITE_INDEX_REG) & RING_MASK;
            written = (write_index - expected) & RING_MASK;
            uint32_t age = esp_cpu_get_cycle_count() - epoch;
            if (age > max_age) { fail(r, RING_FAIL_AGE, age); break; }
            if (written >= THRESHOLD) {
                if (need_next && !prepared) { /* a long slice ran past the deadline */
                    uint32_t tp = esp_cpu_get_cycle_count();
                    reclaim_bank(dual, next);
                    start_probe[next] = (expected + THRESHOLD) & RING_MASK;
                    end_probe[next] = (start_probe[next] + THRESHOLD) & RING_MASK;
                    fill_sentinels(next, start_probe[next], START_GUARD);
                    fill_sentinels(next, end_probe[next], END_GUARD);
                    prepared = true;
                    LD_C0(esp_cpu_get_cycle_count() - tp);
                    write_index = REG_READ(DUMP_WRITE_INDEX_REG) & RING_MASK;
                    written = (write_index - expected) & RING_MASK;
                }
                break;
            }
            if (!stop_checked && written >= THRESHOLD / 2) {
                stop_checked = true;
                if (!stop && duration_us && esp_timer_get_time() - t_start >= duration_us) stop = true;
                /* Nobody has read a frame for 2 s (host closed or hung): end
                 * an open-ended SPEC run instead of streaming forever. */
                if (!stop && spec && !duration_us && esp_timer_get_time() - st.last_ok > 2000000) {
                    stop = true;
                    r->stopped_by_host = true;
                }
                if (!stop && !capture && ring_input_available()) {
                    stop = true;
                    r->stopped_by_host = true;
                }
                continue;
            }
            /* Prepare the next bank as soon as its old unit is retired, and
             * unconditionally with one late-limit of margin left. */
            /* The forced path may retire a unit and emit a frame (~20 k
             * cycles), so its deadline scales with the sample rate. */
            const unsigned prep_cycles=12000;
            uint32_t prep_pairs = prep_cycles / cpp + 1024u;
            if (need_next && !prepared &&
                (bank_idle(dual, next) ||
                 written + prep_pairs + LATE_LIMIT >= THRESHOLD)) {
                uint32_t tp = esp_cpu_get_cycle_count();
                reclaim_bank(dual, next);
                start_probe[next] = (expected + THRESHOLD) & RING_MASK;
                end_probe[next] = (start_probe[next] + THRESHOLD) & RING_MASK;
                fill_sentinels(next, start_probe[next], START_GUARD);
                fill_sentinels(next, end_probe[next], END_GUARD);
                prepared = true;
                LD_C0(esp_cpu_get_cycle_count() - tp);
                continue;
            }
            if (written + 2048u < THRESHOLD && *(volatile uint32_t *)&txq_head != txq_tail) {
                txq_pump();
            }
            /* USB output consumed time since the poll above. Never schedule
             * DSP against that stale write position. */
            write_index = REG_READ(DUMP_WRITE_INDEX_REG) & RING_MASK;
            written = (write_index - expected) & RING_MASK;
            if (written >= THRESHOLD) continue;
            /* Start a slice only if the longest one seen so far still fits
             * before the switch; at 40/80 Msps most blocks are skipped. */
            if (spec && !dual) {
                const unsigned minimum_slice=2000;
                uint32_t slice_cycles = r->work_max > minimum_slice ? r->work_max : minimum_slice;
                uint32_t slice_pairs = slice_cycles / cpp + 128u;
                if (written + slice_pairs + 1024u < THRESHOLD) scalar_work();
            }
        }
        if (r->status) break;

        uint32_t late = written - THRESHOLD;
        if (late > r->late_max) r->late_max = late;
        if (late > LATE_LIMIT) { fail(r, RING_FAIL_LATE, written); break; }

        /* 2. Stop or switch. */
        const bool last = stop;
        if (!last && !prepared) { fail(r, RING_FAIL_ARG, 1); break; } /* cannot happen */
        if (last) {
            REG_WRITE(DUMP_CTRL_REG, ctrl);
            select_banks(bank_sel_saved,0u);
        } else {
            select_banks(bank_sel_saved,1u << next);
            epoch = esp_cpu_get_cycle_count();
        }
        uint32_t t = esp_cpu_get_cycle_count();
        while (esp_cpu_get_cycle_count() - t < settle) {}

        /* 3. Locate the finished unit exactly. */
        uint32_t first, end;
        if (unit == 0) {
            first = find_first(b, (w0 - 1024u) & RING_MASK, 3072u);
            end = find_end(b, write_index, write_index, UNIT0_END_GUARD);
        } else {
            first = find_first(b, start_probe[b], START_GUARD);
            end = find_end(b, end_probe[b], write_index, END_GUARD);
        }
        if (first == NOT_FOUND || (unit && first != expected)) {
            fail(r, RING_FAIL_START, (first & 0xffffu) | (expected << 16));
            break;
        }
        if (end == NOT_FOUND) { fail(r, RING_FAIL_END, write_index); break; }
        uint32_t count = (end - first) & RING_MASK;
        if (count < (unit ? MIN_PAIRS : MIN_PAIRS - 1024u) || count > MAX_PAIRS) {
            fail(r, RING_FAIL_LENGTH, count);
            break;
        }

        if (capture) r->cap[unit] = (ring_unit_t){.bank = (uint16_t)b, .first = (uint16_t)first, .count = count};
        uint32_t start = 0, todo = 0;
        if (spec) {
            uint32_t nblk = count >> spec_log2;
            start = stride_phase;
            todo = start < nblk ? (nblk - start + cfg->stride - 1) / cfg->stride : 0;
            stride_phase = start + todo * cfg->stride - nblk;
        }
        if (spec) {
            if(todo)scalar_accept(b,(first+(start<<spec_log2))&RING_MASK,index+(start<<spec_log2));
        }
        r->units++;
        index += count;
        expected = end;
        b = next;
        prepared = false;
        if (last) break;
    }

    /* Writer stopped (normally or by failure). Finish queued work. */
    REG_WRITE(DUMP_CTRL_REG, 0);
    REG_WRITE(DUMP_BANK_SELECT_REG, bank_sel_saved);
    r->elapsed_us = (uint64_t)(esp_timer_get_time() - t_start);
    r->pairs = index;
    (void)host_input(); /* consume the stop request so the parser never sees it */
    if (spec) {
        while(scalar_work())txq_pump();
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq);

    /* Drain the queue with a deadline; the host may have stopped reading. */
    int64_t deadline = esp_timer_get_time() + 500000;
    while (txq_head != txq_tail && esp_timer_get_time() < deadline) txq_pump();
}
