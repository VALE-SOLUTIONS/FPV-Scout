/* SPDX-License-Identifier: GPL-3.0-or-later
 * Voice alerts and Geiger clicks through the ES8311 codec of the Waveshare ESP32-C5-Touch-LCD-1.69.
 * Clips: voice/voice.bin (tools/voice), 16 kHz IMA ADPCM. Receive-only: nothing here touches the radio.
 */
#include "cyd_board.h"
#if CYD_HAS_CODEC
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "cyd_voice.h"

#define RATE 16000
#define CHUNK 256
#define IDLE_OFF_MS 1500        /* amplifier off after this long without sound (no hiss) */
#define CLICK_SAMPLES (RATE * 40 / 1000)   /* the longest pack (Warble) */
#define GAP_SAMPLES (RATE * 70 / 1000)   /* pause between the words of a phrase */
#define PHRASE_END 0xFF

extern const uint8_t _binary_voice_bin_start[];
static i2s_chan_handle_t tx;
static i2c_master_dev_handle_t codec;
static QueueHandle_t queue;
static atomic_uint clicks;
static atomic_uint volume_reg = 0xAE;
static const uint8_t volumes[3] = {0x9C, 0xAE, 0xBF};   /* DAC volume, 0.5 dB steps: -17.5 / -8.5 / 0 dB */

static const int16_t steps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
    494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
    2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t index_step[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static esp_err_t wr(uint8_t reg, uint8_t value) {
    const uint8_t b[2] = {reg, value};
    return i2c_master_transmit(codec, b, 2, 20);
}

static bool codec_init(void) {
    if (!cyd_i2c_bus) return false;
    i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .scl_speed_hz = 400000};
    for (uint16_t addr = 0x18; addr <= 0x19 && !codec; addr++) {
        if (i2c_master_probe(cyd_i2c_bus, addr, 20) != ESP_OK) continue;
        cfg.device_address = addr;
        if (i2c_master_bus_add_device(cyd_i2c_bus, &cfg, &codec) != ESP_OK) codec = NULL;
    }
    if (!codec) return false;
    /* Espressif's ES8311 bring-up, slave mode, MCLK = 256 fs from the pin (4.096 MHz at 16 kHz). */
    static const uint8_t seq[][2] = {
        {0x00, 0x1F}, {0x00, 0x00}, {0x45, 0x00}, {0x01, 0x30}, {0x02, 0x00}, {0x03, 0x10}, {0x16, 0x24},
        {0x04, 0x10}, {0x05, 0x00}, {0x0B, 0x00}, {0x0C, 0x00}, {0x10, 0x1F}, {0x11, 0x7F}, {0x00, 0x80},
        {0x01, 0x3F}, {0x02, 0x00}, {0x05, 0x00}, {0x03, 0x10}, {0x04, 0x10}, {0x07, 0x00}, {0x08, 0xFF},
        {0x06, 0x03}, {0x09, 0x0C}, {0x0A, 0x0C}, {0x13, 0x10}, {0x1B, 0x0A}, {0x1C, 0x6A}, {0x17, 0xBF},
        {0x0E, 0x02}, {0x12, 0x00}, {0x14, 0x1A}, {0x0D, 0x01}, {0x15, 0x40}, {0x37, 0x08}, {0x31, 0x00},
    };
    for (unsigned i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        if (wr(seq[i][0], seq[i][1]) != ESP_OK) return false;
        if (i == 0) vTaskDelay(pdMS_TO_TICKS(20));
    }
    return wr(0x32, (uint8_t)atomic_load(&volume_reg)) == ESP_OK;
}

static void out(const int16_t *pcm, size_t n) {
    size_t written;
    i2s_channel_write(tx, pcm, n * sizeof(*pcm), &written, portMAX_DELAY);
}

static void silence(unsigned n) {
    static const int16_t zero[CHUNK];
    while (n) { unsigned k = n < CHUNK ? n : CHUNK; out(zero, k); n -= k; }
}

static void play_clip(unsigned id) {
    const uint8_t *pack = _binary_voice_bin_start;
    if (id >= (unsigned)(pack[0] | pack[1] << 8)) return;
    const uint8_t *entry = pack + 2 + 8 * id;
    const uint32_t offset = entry[0] | entry[1] << 8 | entry[2] << 16 | (uint32_t)entry[3] << 24;
    const uint32_t count = entry[4] | entry[5] << 8 | entry[6] << 16 | (uint32_t)entry[7] << 24;
    const uint8_t *data = pack + offset;
    int pred = 0, index = 0;
    int16_t pcm[CHUNK];
    for (uint32_t i = 0; i < count;) {
        unsigned n = 0;
        for (; n < CHUNK && i < count; n++, i++) {
            const unsigned code = data[i >> 1] >> (4 * (i & 1)) & 15;
            const int step = steps[index];
            int diff = step >> 3;
            if (code & 1) diff += step >> 2;
            if (code & 2) diff += step >> 1;
            if (code & 4) diff += step;
            pred += code & 8 ? -diff : diff;
            pred = pred < -32768 ? -32768 : pred > 32767 ? 32767 : pred;
            index += index_step[code & 7];
            index = index < 0 ? 0 : index > 88 ? 88 : index;
            pcm[n] = (int16_t)pred;
        }
        out(pcm, n);
    }
}

/* Geiger click pitch per signal kind (cyd_signal_t): analog, digital, control link, Remote ID. */
static const uint16_t click_hz[5] = {2500, 2500, 3300, 1800, 4200};

/* The sound packs (the watch's geiger.h): pitch at age_us into the click, 0 = silent. */
static unsigned pack_hz(unsigned pack, unsigned base, unsigned age_us) {
    switch (pack) {
    case CYD_CLICK_CRICKET: return age_us % 10000 >= 6000 ? 0 : base + 400 - age_us % 10000 * 400 / 6000;
    case CYD_CLICK_SCRITCH: { unsigned h = (age_us / 2000 + 1) * 2654435761u; h ^= h >> 13; return base - 400 + h % 801; }
    case CYD_CLICK_WARBLE: { const unsigned p = age_us / 2000 % 8, tri = p < 4 ? p : 7 - p; return base - 300 + tri * 200; }
    case CYD_CLICK_TICKING: return base + 200;
    default: return base;
    }
}
static void play_click(unsigned kind) {
    static const uint16_t ms[CYD_CLICK_PACKS] = {17, 28, 20, 40, 4};   /* Classic, Cricket, Scritch, Warble, Ticking */
    int16_t pcm[CLICK_SAMPLES];
    const unsigned pack = cyd_click_pack_get(), base = click_hz[kind < 5 ? kind : 0];
    const unsigned n = RATE * ms[pack < CYD_CLICK_PACKS ? pack : 0] / 1000;
    uint32_t phase = 0;   /* half-periods, scaled by RATE */
    for (unsigned i = 0; i < n; i++) {
        const unsigned hz = pack_hz(pack, base, i * 1000000u / RATE);
        phase += hz * 2;
        pcm[i] = !hz ? 0 : (phase / RATE) & 1 ? -6000 : 6000;
    }
    out(pcm, n);
}

/* A sine from start_hz to end_hz over ms milliseconds, with 5 ms ramps (no clicks at the edges). */
static void play_sweep(unsigned start_hz, unsigned end_hz, unsigned ms) {
    const unsigned total = RATE * ms / 1000, ramp = RATE * 5 / 1000;
    int16_t pcm[CHUNK];
    float phase = 0;
    for (unsigned i = 0; i < total;) {
        unsigned n = 0;
        for (; n < CHUNK && i < total; n++, i++) {
            const float hz = start_hz + ((float)end_hz - start_hz) * i / total;
            phase += 6.2831853f * hz / RATE;
            if (phase > 6.2831853f) phase -= 6.2831853f;
            const unsigned edge = i < total - i ? i : total - i;
            const float gain = edge < ramp ? (float)edge / ramp : 1.0f;
            pcm[n] = (int16_t)(sinf(phase) * 14000 * gain);
        }
        out(pcm, n);
    }
}

/* The alert tone that leads each callout: one shape per kind, so the source is clear before the words. */
static void play_tone(unsigned kind) {
    switch (kind) {
    case 1: play_sweep(988, 988, 120); play_sweep(740, 740, 170); break;                    /* analog: ding-dong */
    case 2:   /* digital: a rising power-up chime (C E G C), three times over */
        for (int k = 0; k < 3; k++) {
            static const uint16_t notes[] = {1047, 1319, 1568, 2093};
            for (int n = 0; n < 4; n++) play_sweep(notes[n], notes[n], n == 3 ? 140 : 70);
            silence(RATE * 90 / 1000);
        }
        break;
    case 3: play_sweep(660, 660, 110); silence(RATE * 60 / 1000); play_sweep(660, 660, 110); break; /* control: low double */
    case 4: play_sweep(700, 1400, 260); break;                                               /* Remote ID: rising */
    }
    silence(GAP_SAMPLES);
}

static void audio_task(void *unused) {
    (void)unused;
    bool on = false;
    TickType_t last = 0;
    for (;;) {
        uint8_t id;
        const bool spoken = xQueueReceive(queue, &id, pdMS_TO_TICKS(10)) == pdTRUE;
        const unsigned click = spoken ? 0 : atomic_exchange(&clicks, 0);   /* kind of the pending click, 0 none */
        if (!spoken && !click) {
            if (on && xTaskGetTickCount() - last > pdMS_TO_TICKS(IDLE_OFF_MS)) {
                cyd_speaker_amp(false);
                i2s_channel_disable(tx);
                on = false;
            }
            continue;
        }
        if (!on) {
            i2s_channel_enable(tx);
            silence(GAP_SAMPLES);   /* MCLK settles before the amplifier opens */
            cyd_speaker_amp(true);
            on = true;
        }
        if (spoken) {
            atomic_store(&clicks, 0);   /* clicks during a phrase are dropped, not queued */
            if (id == PHRASE_END) silence(GAP_SAMPLES * 3);
            else if (id >= CYD_AUDIO_TONE(0)) play_tone(id - CYD_AUDIO_TONE(0));
            else { play_clip(id); silence(GAP_SAMPLES); }
        } else play_click(click);
        last = xTaskGetTickCount();
    }
}

bool cyd_audio_init(void) {
    if (queue) return true;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    cc.auto_clear_after_cb = true;   /* an underrun sends zeros, not the last buffer again */
    if (i2s_new_channel(&cc, &tx, NULL) != ESP_OK) return false;
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.mclk = 0, .bclk = 1, .ws = 3, .dout = 10, .din = I2S_GPIO_UNUSED},
    };
    if (i2s_channel_init_std_mode(tx, &sc) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) goto fail;
    const bool ready = codec_init();   /* with MCLK already running */
    i2s_channel_disable(tx);
    if (!ready) { printf("SCOUT audio codec not answering\n"); goto fail; }
    cyd_speaker_amp(false);
    queue = xQueueCreate(48, 1);
    if (queue && xTaskCreate(audio_task, "scout_audio", 4096, NULL, 3, NULL) == pdPASS) return true;
    if (queue) { vQueueDelete(queue); queue = NULL; }
fail:
    i2s_del_channel(tx);
    tx = NULL;
    return false;
}

void cyd_audio_say(const uint8_t *ids, unsigned count) {
    if (!queue || uxQueueSpacesAvailable(queue) < count + 1) return;   /* whole phrases or nothing */
    for (unsigned i = 0; i < count; i++) xQueueSend(queue, &ids[i], 0);
    const uint8_t end = PHRASE_END;
    xQueueSend(queue, &end, 0);
}

void cyd_audio_click(unsigned kind) { if (queue) atomic_store(&clicks, kind ? kind : 1); }

void cyd_audio_volume(unsigned level) {
    atomic_store(&volume_reg, volumes[level < 3 ? level : 2]);
    if (codec) wr(0x32, (uint8_t)atomic_load(&volume_reg));
}

void cyd_audio_stop(void) { if (queue) xQueueReset(queue); }
#else
void cyd_audio_stop(void) {}
bool cyd_audio_init(void) { return false; }
void cyd_audio_say(const uint8_t *ids, unsigned count) { (void)ids; (void)count; }
void cyd_audio_click(unsigned kind) { (void)kind; }
void cyd_audio_volume(unsigned level) { (void)level; }
#endif
