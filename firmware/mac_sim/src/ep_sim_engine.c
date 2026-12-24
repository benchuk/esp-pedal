/**
 * @file ep_sim_engine.c
 * @brief esp-pedal simulator engine: 6 C11 effects + always-on pre-FX tuner +
 *        post-FX level meter + WAV I/O, exported as a flat C ABI.
 *
 *   file / live in -> input gain -> dry --+--> [effect | true bypass] --> out
 *                                         |                               |
 *                                  TUNER (pre-FX)                  LEVEL (post-FX)
 * License: MIT
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include "ep_sim_api.h"
#include "../../sdk/esp_pedal_sdk.h"
#include "../../meters/dsp_meters.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

extern const ep_effect_t ep_fx_overdrive;
extern const ep_effect_t ep_fx_fuzz;
extern const ep_effect_t ep_fx_octave_fuzz;
extern const ep_effect_t ep_fx_echo;
extern const ep_effect_t ep_fx_flanger;
extern const ep_effect_t ep_fx_optical_vibe;
extern const ep_effect_t ep_fx_vox_morph;
extern const ep_effect_t ep_fx_asym_drive;
extern const ep_effect_t ep_fx_mid_drive;
extern const ep_effect_t ep_fx_analog_chorus;
extern const ep_effect_t ep_fx_tremolo;
extern const ep_effect_t ep_fx_spatial_4d;
extern const ep_effect_t ep_fx_poly_overtone;
extern const ep_effect_t ep_fx_dynamic_wah;
extern const ep_effect_t ep_fx_phase_shifter;
extern const ep_effect_t ep_fx_vibrato;
extern const ep_effect_t ep_fx_rotary;

static const ep_effect_t *const g_fx[EP_SIM_NUM_EFFECTS] = {
    &ep_fx_overdrive, &ep_fx_fuzz, &ep_fx_octave_fuzz, &ep_fx_echo, &ep_fx_flanger, &ep_fx_optical_vibe,
    &ep_fx_vox_morph, &ep_fx_asym_drive, &ep_fx_mid_drive, &ep_fx_analog_chorus, &ep_fx_tremolo,
    &ep_fx_spatial_4d, &ep_fx_poly_overtone, &ep_fx_dynamic_wah, &ep_fx_phase_shifter,
    &ep_fx_vibrato, &ep_fx_rotary
};

/* Default signal order: Drives/Voice/Wah -> Modulations -> Time */
static const int g_default_order[EP_CHAIN_MAX_SLOTS] = {
    6, 7, 8, 13, 0, 1, 2, 12, 9, 11, 14, 4, 5, 15, 16, 10, 3
};

static const char *const g_short_names[EP_SIM_NUM_EFFECTS] = {
    "OD", "FZ", "OC", "EC", "FL", "OV",
    "VM", "AD", "MD", "CH", "TR", "4D", "PO", "AW", "PH", "VB", "RT"
};

/* Estimated ESP32-S3 Core 1 @ 240 MHz load per effect (64-sample blocks, 48 kHz) */
static const float g_cpu_pct[EP_SIM_NUM_EFFECTS] = {
    8.0f, 7.0f, 8.0f, 5.0f, 8.0f, 9.0f,
    11.0f, 7.0f, 7.0f, 6.0f, 3.0f, 7.0f, 10.0f, 6.0f, 7.0f, 5.0f, 8.0f
};
#define EP_CHAIN_CPU_BASE_PCT 3.0f     /* OS + tuner + meters */
#define EP_CHAIN_RAMP_SAMPLES 240.0f  /* 5 ms ON/OFF crossfade */
#define EP_CHAIN_DC_TAU       240.0f  /* 5 ms decay of the reorder de-click correction */

/* default pot positions per effect, chosen to sound good immediately */
static const float g_default_pots[EP_SIM_NUM_EFFECTS][3] = {
    { 0.55f, 0.50f, 0.80f },   /* 0 Overdrive: Drive, Tone, Level */
    { 0.60f, 0.50f, 0.75f },   /* 1 Fuzz: Fuzz, Tone, Level */
    { 0.65f, 0.70f, 0.75f },   /* 2 Octave Fuzz: Fuzz, Octave, Level */
    { 0.45f, 0.45f, 0.40f },   /* 3 Echo: Time, Feedback, Mix */
    { 0.35f, 0.80f, 0.85f },   /* 4 Flanger: Rate, Depth, Feedback */
    { 0.588f, 0.85f, 0.00f },  /* 5 Optical Vibe: Speed, Intensity, Mix */
    { 0.62f, 0.72f, 0.45f },   /* 6 Vox Morph: Pitch (+2.9 st), Formant (+5.3 st), Harmonics */
    { 0.60f, 0.55f, 0.78f },   /* 7 Asym Drive: Drive, Tone, Level */
    { 0.55f, 0.52f, 0.80f },   /* 8 Mid Drive: Drive, Tone, Level */
    { 0.35f, 0.65f, 0.65f },   /* 9 Analog Chorus: Rate, Depth, Level */
    { 0.48f, 0.45f, 0.75f },   /* 10 Tremolo: Rate, Wave, Depth */
    { 0.50f, 0.75f, 0.70f },   /* 11 4D Spatial: Mode (3), Width, Mix */
    { 0.45f, 0.65f, 0.55f },   /* 12 Poly Overtone: Detune, Tone, Balance */
    { 0.62f, 0.35f, 0.50f },   /* 13 Auto Wah: Sens, Manual, Decay */
    { 0.38f, 0.78f, 0.55f },   /* 14 Phase Shifter: Rate, Depth, Res */
    { 0.45f, 0.65f, 0.30f },   /* 15 Vibrato: Rate, Depth, Rise */
    { 0.50f, 0.60f, 0.35f },   /* 16 Rotary: Speed, Balance, Drive */
};

#define SCOPE 1024
#define SPEC_FFT 2048

typedef struct {
    size_t internal, psram;
} alloc_stats_t;

struct ep_sim {
    pthread_mutex_t lock;
    const ep_host_t *host;
    void *fx_state[EP_SIM_NUM_EFFECTS];
    int   effect;
    bool  bypass;
    float pots[EP_SIM_NUM_EFFECTS][3];
    float in_gain;
    ep_meters_t *meters;

    float   *audio;       /* mono 48 kHz source */
    uint32_t length;
    double   pos;
    bool     playing, loop;
    int      src_rate;

    float scope_in[SCOPE], scope_out[SCOPE];
    uint32_t scope_wr;
    float spec_buf[SPEC_FFT];
    uint32_t spec_wr;
    uint32_t nan_count, blocks;
    double cpu_load;
    uint32_t block_index;

    /* Multi-FX chain (EP-15) */
    bool  chain_mode;
    int   chain_order[EP_CHAIN_MAX_SLOTS];     /* effect index per position */
    bool  chain_on[EP_SIM_NUM_EFFECTS];        /* enabled flag per effect */
    float chain_mix[EP_SIM_NUM_EFFECTS];       /* wet amount 0..1, ramped for click-free ON/OFF */
    float chain_prev[EP_SIM_NUM_EFFECTS];      /* last output of the effect (running) */
    float chain_last_out;                      /* last final chain output sample */
    float chain_dc;                            /* decaying correction after a reorder */
    float chain_dc_coef;
    bool  chain_reorder_pending;
    bool  chain_solo;                          /* SOLO audition: only the focused effect is heard */
};

/* ------------------------------------------------------------- allocator */
static void *host_alloc(size_t bytes, ep_mem_kind_t kind)
{
    (void)kind;
    return calloc(1, bytes ? bytes : 1);
}
static void host_release(void *p) { free(p); }

static const ep_host_t g_host = {
    .sdk_version = EP_SDK_VERSION,
    .sample_rate = EP_SAMPLE_RATE,
    .block_size = EP_BLOCK_DEFAULT,
    .alloc = host_alloc,
    .release = host_release,
    .log = NULL,
};

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ------------------------------------------------------------- lifecycle */
ep_sim_t *ep_sim_create(void)
{
    ep_sim_t *s = (ep_sim_t *)calloc(1, sizeof(ep_sim_t));
    if (!s) return NULL;
    pthread_mutex_init(&s->lock, NULL);
    s->host = &g_host;
    for (int i = 0; i < EP_SIM_NUM_EFFECTS; i++) {
        s->fx_state[i] = g_fx[i]->init(&g_host);
        if (!s->fx_state[i]) { ep_sim_destroy(s); return NULL; }
        for (int p = 0; p < 3; p++) s->pots[i][p] = g_default_pots[i][p];
    }
    s->meters = ep_meters_create();
    if (!s->meters) { ep_sim_destroy(s); return NULL; }
    s->in_gain = 1.0f;
    s->loop = true;
    s->src_rate = EP_SAMPLE_RATE;
    s->chain_mode = false;   /* legacy single-effect behaviour until enabled */
    for (int i = 0; i < EP_CHAIN_MAX_SLOTS; i++) s->chain_order[i] = g_default_order[i];
    s->chain_on[0] = true;   /* Overdrive ON */
    s->chain_on[3] = true;   /* Echo ON */
    for (int i = 0; i < EP_SIM_NUM_EFFECTS; i++) {
        s->chain_mix[i] = s->chain_on[i] ? 1.0f : 0.0f;
    }
    s->chain_dc_coef = expf(-1.0f / EP_CHAIN_DC_TAU);
    s->effect = 0;           /* focused on Overdrive */
    return s;
}

void ep_sim_destroy(ep_sim_t *s)
{
    if (!s) return;
    for (int i = 0; i < EP_SIM_NUM_EFFECTS; i++)
        if (s->fx_state[i]) g_fx[i]->deinit(s->fx_state[i]);
    if (s->meters) ep_meters_destroy(s->meters);
    free(s->audio);
    pthread_mutex_destroy(&s->lock);
    free(s);
}

/* ------------------------------------------------------------- WAV input */
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static int set_audio_locked(ep_sim_t *s, float *mono, uint32_t n, int rate)
{
    /* resample to 48 kHz with linear interpolation if needed */
    if (rate != (int)EP_SAMPLE_RATE && rate > 0) {
        double ratio = (double)EP_SAMPLE_RATE / (double)rate;
        uint32_t m = (uint32_t)((double)n * ratio);
        float *r = (float *)calloc(m ? m : 1, sizeof(float));
        if (!r) { free(mono); return -3; }
        for (uint32_t i = 0; i < m; i++) {
            double sp = (double)i / ratio;
            uint32_t i0 = (uint32_t)sp;
            uint32_t i1 = i0 + 1 < n ? i0 + 1 : n - 1;
            double fr = sp - (double)i0;
            if (i0 >= n) { i0 = n - 1; }
            r[i] = (float)(mono[i0] + fr * (mono[i1] - mono[i0]));
        }
        free(mono);
        mono = r;
        n = m;
    }
    for (uint32_t i = 0; i < n; i++) if (!isfinite(mono[i])) mono[i] = 0.0f;
    free(s->audio);
    s->audio = mono;
    s->length = n;
    s->pos = 0.0;
    s->src_rate = rate;
    ep_meters_reset(s->meters);
    return 0;
}

int ep_sim_load_samples(ep_sim_t *s, const float *mono, int n, int src_rate)
{
    if (!s || !mono || n <= 0) return -1;
    float *c = (float *)malloc((size_t)n * sizeof(float));
    if (!c) return -3;
    memcpy(c, mono, (size_t)n * sizeof(float));
    pthread_mutex_lock(&s->lock);
    int rc = set_audio_locked(s, c, (uint32_t)n, src_rate > 0 ? src_rate : (int)EP_SAMPLE_RATE);
    pthread_mutex_unlock(&s->lock);
    return rc;
}

int ep_sim_load_wav(ep_sim_t *s, const uint8_t *d, int len)
{
    if (!s || !d || len < 44) return -1;
    if (memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) return -2;
    int pos = 12;
    int fmt = 0, ch = 0, rate = 0, bits = 0;
    const uint8_t *data = NULL;
    uint32_t dlen = 0;
    while (pos + 8 <= len) {
        uint32_t sz = rd32(d + pos + 4);
        const uint8_t *body = d + pos + 8;
        if (memcmp(d + pos, "fmt ", 4) == 0 && sz >= 16 && pos + 8 + 16 <= len) {
            fmt = rd16(body); ch = rd16(body + 2); rate = (int)rd32(body + 4); bits = rd16(body + 14);
            if (fmt == 0xFFFE && sz >= 26) fmt = rd16(body + 24);  /* WAVE_FORMAT_EXTENSIBLE */
        } else if (memcmp(d + pos, "data", 4) == 0) {
            data = body;
            dlen = sz;
            if ((uint64_t)pos + 8 + dlen > (uint64_t)len) dlen = (uint32_t)(len - pos - 8);
        }
        pos += 8 + (int)sz + (int)(sz & 1u);
    }
    if (!data || ch <= 0 || rate <= 0) return -2;
    int bytes = bits / 8;
    if (bytes <= 0) return -4;
    if (!((fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && (bits == 32 || bits == 64)))) return -4;
    uint32_t frames = dlen / (uint32_t)(bytes * ch);
    if (frames == 0) return -5;
    float *mono = (float *)calloc(frames, sizeof(float));
    if (!mono) return -3;
    for (uint32_t i = 0; i < frames; i++) {
        float acc = 0.0f;
        for (int c = 0; c < ch; c++) {
            const uint8_t *p = data + ((size_t)i * (size_t)ch + (size_t)c) * (size_t)bytes;
            float v = 0.0f;
            if (fmt == 3 && bits == 32) { uint32_t u = rd32(p); memcpy(&v, &u, 4); }
            else if (fmt == 3 && bits == 64) {
                uint64_t u = (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
                double dv; memcpy(&dv, &u, 8); v = (float)dv;
            } else if (bits == 8) v = ((float)p[0] - 128.0f) / 128.0f;
            else if (bits == 16) v = (float)(int16_t)rd16(p) / 32768.0f;
            else if (bits == 24) {
                int32_t u = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16));
                if (u & 0x800000) u |= ~0xFFFFFF;
                v = (float)u / 8388608.0f;
            } else if (bits == 32) v = (float)((int32_t)rd32(p)) / 2147483648.0f;
            acc += v;
        }
        mono[i] = acc / (float)ch;
    }
    pthread_mutex_lock(&s->lock);
    int rc = set_audio_locked(s, mono, frames, rate);
    s->playing = false;
    pthread_mutex_unlock(&s->lock);
    return rc;
}

/* ------------------------------------------------------------- controls */
void ep_sim_set_effect(ep_sim_t *s, int index)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    if (index >= 0 && index < EP_SIM_NUM_EFFECTS) s->effect = index;
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_set_bypass(ep_sim_t *s, int bypass)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->bypass = bypass != 0;
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_set_pot(ep_sim_t *s, int pot, float value)
{
    if (!s || pot < 0 || pot > 2) return;
    pthread_mutex_lock(&s->lock);
    s->pots[s->effect][pot] = clampf(value, 0.0f, 1.0f);
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_set_led_mode(ep_sim_t *s, int mode)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    if (mode < 0) ep_meters_toggle_led_mode(s->meters);
    else ep_meters_set_led_mode(s->meters, mode ? EP_LED_MODE_TUNER : EP_LED_MODE_LEVEL);
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_set_playing(ep_sim_t *s, int playing)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->playing = playing != 0 && s->length > 0;
    if (s->playing && s->pos >= (double)s->length) s->pos = 0.0;
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_set_loop(ep_sim_t *s, int loop)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->loop = loop != 0;
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_seek(ep_sim_t *s, float p)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->pos = (double)clampf(p, 0.0f, 1.0f) * (double)s->length;
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_set_input_gain_db(ep_sim_t *s, float db)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->in_gain = powf(10.0f, clampf(db, -40.0f, 20.0f) / 20.0f);
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_set_param(ep_sim_t *s, int effect, int param, int value)
{
    if (!s || effect < 0 || effect >= EP_SIM_NUM_EFFECTS) return;
    pthread_mutex_lock(&s->lock);
    if (g_fx[effect]->set_param) g_fx[effect]->set_param(s->fx_state[effect], param, value);
    pthread_mutex_unlock(&s->lock);
}

int ep_sim_get_param(ep_sim_t *s, int effect, int param)
{
    if (!s || effect < 0 || effect >= EP_SIM_NUM_EFFECTS) return 0;
    pthread_mutex_lock(&s->lock);
    int v = g_fx[effect]->get_param ? (int)g_fx[effect]->get_param(s->fx_state[effect], param) : 0;
    pthread_mutex_unlock(&s->lock);
    return v;
}

void ep_sim_footswitch(ep_sim_t *s, int fs, int event)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    const ep_effect_t *fx = g_fx[s->effect];
    if (fx->on_footswitch && (fs == 0 || fs == 1))
        fx->on_footswitch(s->fx_state[s->effect], fs == 0 ? EP_FS_LEFT : EP_FS_RIGHT, (ep_fs_event_t)event);
    pthread_mutex_unlock(&s->lock);
}

/* ------------------------------------------------------------- Multi-FX chain processing
 * in -> slot 0 -> slot 1 -> ... -> slot 5 -> out, all on the same block (zero added latency).
 * Every effect instance is always run ("kept warm"), even while OFF, so its internal
 * filters / LFOs / delay lines stay in sync with the live signal; an OFF effect simply
 * contributes a dry passthrough. ON/OFF is a 5 ms linear ramp and a reorder crossfades
 * each effect's output over 8 ms, so toggling and reordering are click-free. */
static void chain_process_locked(ep_sim_t *s, const float *dry, float *wet, int m)
{
    float a[EP_BLOCK_DEFAULT];
    float b[EP_BLOCK_DEFAULT];
    const float ramp = 1.0f / EP_CHAIN_RAMP_SAMPLES;
    memcpy(a, dry, (size_t)m * sizeof(float));

    for (int pos = 0; pos < EP_CHAIN_MAX_SLOTS; pos++) {
        int e = s->chain_order[pos];
        const ep_effect_t *fx = g_fx[e];
        ep_controls_t ctl;
        for (int p = 0; p < 3; p++) ctl.pot[p] = s->pots[e][p];
        ctl.block_index = s->block_index;
        ctl.bypassed = false;
        fx->process_block(s->fx_state[e], a, b, (uint32_t)m, &ctl);

        float target = s->chain_on[e] ? 1.0f : 0.0f;
        if (s->chain_solo) target = (e == s->effect) ? 1.0f : 0.0f;   /* solo audition, chain_on untouched */
        float mix = s->chain_mix[e];
        float last = s->chain_prev[e];
        for (int i = 0; i < m; i++) {
            float w = b[i];
            if (!isfinite(w)) { w = a[i]; s->nan_count++; }
            if (mix < target) { mix += ramp; if (mix > target) mix = target; }
            else if (mix > target) { mix -= ramp; if (mix < target) mix = target; }
            float y = a[i] + mix * (w - a[i]);
            last = y;
            a[i] = y;
        }
        s->chain_mix[e] = mix;
        s->chain_prev[e] = last;
    }
    for (int i = 0; i < m; i++) {
        float v = a[i];
        if (!isfinite(v)) { v = 0.0f; s->nan_count++; }
        else if (v > 1.0f) v = 1.0f;
        else if (v < -1.0f) v = -1.0f;
        wet[i] = v;
    }
    /* Reorder de-click: a swap can change the waveform instantly (e.g. a delay
     * line feeding a fuzz). Cancel the step at the junction and let the
     * correction decay exponentially (~5 ms), so the output stays continuous. */
    if (s->chain_reorder_pending && m > 0) {
        s->chain_dc = s->chain_last_out - wet[0];
        s->chain_reorder_pending = false;
    }
    if (s->chain_dc != 0.0f) {
        for (int i = 0; i < m; i++) {
            float v = wet[i] + s->chain_dc;
            if (v > 1.0f) v = 1.0f;
            else if (v < -1.0f) v = -1.0f;
            wet[i] = v;
            s->chain_dc *= s->chain_dc_coef;
        }
        if (fabsf(s->chain_dc) < 1.0e-5f) s->chain_dc = 0.0f;
    }
    if (m > 0) s->chain_last_out = wet[m - 1];
}

/* ------------------------------------------------------------- processing */
static void process_locked(ep_sim_t *s, const float *in, float *out, int n)
{
    float dry[EP_BLOCK_DEFAULT];
    float wet[EP_BLOCK_DEFAULT];
    int done = 0;
    while (done < n) {
        int m = n - done;
        if (m > (int)EP_BLOCK_DEFAULT) m = (int)EP_BLOCK_DEFAULT;
        for (int i = 0; i < m; i++) {
            float v = in[done + i] * s->in_gain;
            dry[i] = isfinite(v) ? v : 0.0f;
        }
        /* pre-FX tuner always listens to the dry input */
        ep_meters_feed_input(s->meters, dry, (uint32_t)m);

        if (s->bypass) {
            memcpy(wet, dry, (size_t)m * sizeof(float));   /* true bypass: bit-exact dry */
        } else if (s->chain_mode) {
            chain_process_locked(s, dry, wet, m);
        } else {
            ep_controls_t ctl;
            for (int p = 0; p < 3; p++) ctl.pot[p] = s->pots[s->effect][p];
            ctl.block_index = s->block_index;
            ctl.bypassed = false;
            const ep_effect_t *fx = g_fx[s->effect];
            fx->process_block(s->fx_state[s->effect], dry, wet, (uint32_t)m, &ctl);
            for (int i = 0; i < m; i++) {
                if (!isfinite(wet[i])) { wet[i] = 0.0f; s->nan_count++; }
                else if (wet[i] > 1.0f) wet[i] = 1.0f;
                else if (wet[i] < -1.0f) wet[i] = -1.0f;
            }
        }
        if (!s->chain_mode || s->bypass) {
            s->chain_last_out = wet[m - 1];
            s->chain_dc = 0.0f;
            s->chain_reorder_pending = false;
        }
        /* post-FX level meter always listens to the final output */
        ep_meters_feed_output(s->meters, wet, (uint32_t)m);

        for (int i = 0; i < m; i++) {
            out[done + i] = wet[i];
            s->scope_in[s->scope_wr] = dry[i];
            s->scope_out[s->scope_wr] = wet[i];
            s->scope_wr = (s->scope_wr + 1) % SCOPE;
            s->spec_buf[s->spec_wr] = wet[i];
            s->spec_wr = (s->spec_wr + 1) % SPEC_FFT;
        }
        s->block_index++;
        s->blocks++;
        done += m;
    }
}

void ep_sim_process_block(ep_sim_t *s, float *out, int n)
{
    if (!s || !out || n <= 0) return;
    pthread_mutex_lock(&s->lock);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    float in[EP_BLOCK_DEFAULT];
    int done = 0;
    while (done < n) {
        int m = n - done;
        if (m > (int)EP_BLOCK_DEFAULT) m = (int)EP_BLOCK_DEFAULT;
        for (int i = 0; i < m; i++) {
            float v = 0.0f;
            if (s->playing && s->audio && s->length > 0) {
                uint32_t ip = (uint32_t)s->pos;
                if (ip < s->length) v = s->audio[ip];
                s->pos += 1.0;
                if (s->pos >= (double)s->length) {
                    if (s->loop) s->pos = 0.0;
                    else { s->pos = (double)s->length; s->playing = false; }
                }
            }
            in[i] = v;
        }
        process_locked(s, in, out + done, m);
        done += m;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double dt = (double)(t1.tv_sec - t0.tv_sec) + 1e-9 * (double)(t1.tv_nsec - t0.tv_nsec);
    double rt = (double)n / (double)EP_SAMPLE_RATE;
    s->cpu_load += 0.1 * (dt / rt - s->cpu_load);
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_process_input(ep_sim_t *s, const float *in, float *out, int n)
{
    if (!s || !in || !out || n <= 0) return;
    pthread_mutex_lock(&s->lock);
    process_locked(s, in, out, n);
    pthread_mutex_unlock(&s->lock);
}

/* ------------------------------------------------------------- state */
void ep_sim_get_state(ep_sim_t *s, float *o)
{
    if (!s || !o) return;
    pthread_mutex_lock(&s->lock);
    ep_meters_state_t ms;
    ep_meters_get_state(s->meters, &ms);
    memset(o, 0, EP_SIM_STATE_FLOATS * sizeof(float));
    o[EP_ST_EFFECT] = (float)s->effect;
    o[EP_ST_BYPASS] = s->bypass ? 1.0f : 0.0f;
    o[EP_ST_LED_MODE] = (float)ms.led_mode;
    for (int p = 0; p < 3; p++) o[EP_ST_POT0 + p] = s->pots[s->effect][p];
    o[EP_ST_TUNER_HZ] = ms.tuner_hz;
    o[EP_ST_TUNER_CENTS] = ms.tuner_cents;
    o[EP_ST_TUNER_MIDI] = (float)ms.tuner_midi;
    o[EP_ST_TUNER_VALID] = ms.tuner_valid ? 1.0f : 0.0f;
    o[EP_ST_RMS_DB] = ms.rms_db;
    o[EP_ST_PEAK_DB] = ms.peak_db;
    o[EP_ST_PEAK_HOLD_DB] = ms.peak_hold_db;
    o[EP_ST_CLIP] = ms.clip ? 1.0f : 0.0f;
    o[EP_ST_PLAYING] = s->playing ? 1.0f : 0.0f;
    o[EP_ST_POSITION] = s->length ? (float)(s->pos / (double)s->length) : 0.0f;
    o[EP_ST_LENGTH_SEC] = (float)s->length / (float)EP_SAMPLE_RATE;
    o[EP_ST_SAMPLE_RATE] = (float)EP_SAMPLE_RATE;
    o[EP_ST_LOOP] = s->loop ? 1.0f : 0.0f;
    o[EP_ST_INPUT_GAIN_DB] = 20.0f * log10f(s->in_gain);
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        o[EP_ST_LED_BASE + 3 * i] = (float)ms.leds[i].r;
        o[EP_ST_LED_BASE + 3 * i + 1] = (float)ms.leds[i].g;
        o[EP_ST_LED_BASE + 3 * i + 2] = (float)ms.leds[i].b;
    }
    o[EP_ST_CPU_LOAD] = (float)s->cpu_load;
    o[EP_ST_NAN_COUNT] = (float)s->nan_count;
    o[EP_ST_BLOCKS] = (float)s->blocks;
    pthread_mutex_unlock(&s->lock);
}

int ep_sim_get_scope(ep_sim_t *s, int which, float *out, int n)
{
    if (!s || !out || n <= 0) return 0;
    if (n > SCOPE) n = SCOPE;
    pthread_mutex_lock(&s->lock);
    const float *src = which ? s->scope_out : s->scope_in;
    uint32_t start = (s->scope_wr + SCOPE - (uint32_t)n) % SCOPE;
    for (int i = 0; i < n; i++) out[i] = src[(start + (uint32_t)i) % SCOPE];
    pthread_mutex_unlock(&s->lock);
    return n;
}

/* iterative radix-2 FFT for the spectrum display */
static void fft(float *re, float *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * (float)EP_PI / (float)len;
        for (int i = 0; i < n; i += len) {
            for (int k = 0; k < len / 2; k++) {
                float wr = cosf(ang * (float)k), wi = sinf(ang * (float)k);
                float ur = re[i + k], ui = im[i + k];
                float vr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
                float vi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
                re[i + k] = ur + vr; im[i + k] = ui + vi;
                re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
            }
        }
    }
}

int ep_sim_get_spectrum(ep_sim_t *s, float *out_db, int n)
{
    if (!s || !out_db || n <= 0) return 0;
    static _Thread_local float re[SPEC_FFT], im[SPEC_FFT];
    pthread_mutex_lock(&s->lock);
    for (int i = 0; i < SPEC_FFT; i++) {
        float w = 0.5f - 0.5f * cosf(2.0f * (float)EP_PI * (float)i / (float)(SPEC_FFT - 1));
        re[i] = s->spec_buf[(s->spec_wr + (uint32_t)i) % SPEC_FFT] * w;
        im[i] = 0.0f;
    }
    pthread_mutex_unlock(&s->lock);
    fft(re, im, SPEC_FFT);
    for (int b = 0; b < n; b++) {
        float f0 = 40.0f * powf(16000.0f / 40.0f, (float)b / (float)n);
        float f1 = 40.0f * powf(16000.0f / 40.0f, (float)(b + 1) / (float)n);
        int k0 = (int)(f0 * SPEC_FFT / (float)EP_SAMPLE_RATE);
        int k1 = (int)(f1 * SPEC_FFT / (float)EP_SAMPLE_RATE);
        if (k1 <= k0) k1 = k0 + 1;
        float mx = 0.0f;
        for (int k = k0; k < k1 && k < SPEC_FFT / 2; k++) {
            float mg = sqrtf(re[k] * re[k] + im[k] * im[k]);
            if (mg > mx) mx = mg;
        }
        float db = 20.0f * log10f(mx / (float)(SPEC_FFT / 4) + 1e-9f);
        out_db[b] = db < -120.0f ? -120.0f : db;
    }
    return n;
}

/* ------------------------------------------------------------- strings */
const char *ep_sim_effect_name(int index)
{
    if (index < 0 || index >= EP_SIM_NUM_EFFECTS) return "";
    return g_fx[index]->name;
}

const char *ep_sim_pot_name(int effect, int pot)
{
    if (effect < 0 || effect >= EP_SIM_NUM_EFFECTS || pot < 0 || pot > 2) return "";
    return g_fx[effect]->pot_names[pot];
}

void ep_sim_format_pot(ep_sim_t *s, int pot, char *buf, int len)
{
    if (!buf || len <= 0) return;
    buf[0] = 0;
    if (!s || pot < 0 || pot > 2) return;
    pthread_mutex_lock(&s->lock);
    const ep_effect_t *fx = g_fx[s->effect];
    float v = s->pots[s->effect][pot];
    if (fx->format_pot) fx->format_pot(s->fx_state[s->effect], pot, v, buf, (size_t)len);
    else snprintf(buf, (size_t)len, "%.0f %%", 100.0f * v);
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_tuner_note(ep_sim_t *s, char *buf, int len)
{
    if (!buf || len <= 0) return;
    buf[0] = 0;
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    ep_meters_state_t ms;
    ep_meters_get_state(s->meters, &ms);
    snprintf(buf, (size_t)len, "%s", ms.tuner_note);
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_status_text(ep_sim_t *s, char *buf, int len)
{
    if (!buf || len <= 0) return;
    buf[0] = 0;
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    const ep_effect_t *fx = g_fx[s->effect];
    if (fx->get_status_text) {
        ep_status_t st;
        fx->get_status_text(s->fx_state[s->effect], &st);
        snprintf(buf, (size_t)len, "%s", st.text);
    }
    pthread_mutex_unlock(&s->lock);
}

const char *ep_sim_version(void) { return "esp-pedal simulator 1.0.0 (C11 DSP, 48 kHz)"; }

/* ------------------------------------------------------------- Multi-FX chain API */
static int chain_focus_pos_locked(const ep_sim_t *s)
{
    for (int i = 0; i < EP_CHAIN_MAX_SLOTS; i++)
        if (s->chain_order[i] == s->effect) return i;
    return 0;
}

void ep_sim_chain_set_mode(ep_sim_t *s, bool enabled)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    if (enabled && !s->chain_mode) {
        /* entering chain mode: start every ramp from the current ON/OFF state */
        for (int i = 0; i < EP_SIM_NUM_EFFECTS; i++) {
            s->chain_mix[i] = s->chain_on[i] ? 1.0f : 0.0f;
        }
    }
    s->chain_mode = enabled;
    pthread_mutex_unlock(&s->lock);
}

bool ep_sim_chain_is_mode(ep_sim_t *s)
{
    if (!s) return false;
    pthread_mutex_lock(&s->lock);
    bool m = s->chain_mode;
    pthread_mutex_unlock(&s->lock);
    return m;
}

void ep_sim_chain_set_enabled(ep_sim_t *s, int pos, bool on)
{
    if (!s || pos < 0 || pos >= EP_CHAIN_MAX_SLOTS) return;
    pthread_mutex_lock(&s->lock);
    s->chain_on[s->chain_order[pos]] = on;
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_chain_set_solo(ep_sim_t *s, bool on)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->chain_solo = on;
    pthread_mutex_unlock(&s->lock);
}

bool ep_sim_chain_get_solo(ep_sim_t *s)
{
    if (!s) return false;
    pthread_mutex_lock(&s->lock);
    bool v = s->chain_solo;
    pthread_mutex_unlock(&s->lock);
    return v;
}

void ep_sim_chain_toggle_slot(ep_sim_t *s, int pos)
{
    if (!s || pos < 0 || pos >= EP_CHAIN_MAX_SLOTS) return;
    pthread_mutex_lock(&s->lock);
    int e = s->chain_order[pos];
    s->chain_on[e] = !s->chain_on[e];
    pthread_mutex_unlock(&s->lock);
}

bool ep_sim_chain_slot_enabled(ep_sim_t *s, int pos)
{
    if (!s || pos < 0 || pos >= EP_CHAIN_MAX_SLOTS) return false;
    pthread_mutex_lock(&s->lock);
    bool on = s->chain_on[s->chain_order[pos]];
    pthread_mutex_unlock(&s->lock);
    return on;
}

int ep_sim_chain_move_slot(ep_sim_t *s, int pos, int delta)
{
    if (!s || pos < 0 || pos >= EP_CHAIN_MAX_SLOTS) return pos;
    pthread_mutex_lock(&s->lock);
    int dst = pos + (delta < 0 ? -1 : delta > 0 ? 1 : 0);
    if (delta != 0 && dst >= 0 && dst < EP_CHAIN_MAX_SLOTS) {
        int t = s->chain_order[pos];
        s->chain_order[pos] = s->chain_order[dst];
        s->chain_order[dst] = t;
        /* click-free: crossfade both moved effects from their previous output */
        s->chain_reorder_pending = true;
        pos = dst;
    }
    pthread_mutex_unlock(&s->lock);
    return pos;
}

void ep_sim_chain_focus_slot(ep_sim_t *s, int pos)
{
    if (!s || pos < 0 || pos >= EP_CHAIN_MAX_SLOTS) return;
    pthread_mutex_lock(&s->lock);
    s->effect = s->chain_order[pos];
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_chain_focus_step(ep_sim_t *s, int delta)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    int p = chain_focus_pos_locked(s);
    p = (p + delta % EP_CHAIN_MAX_SLOTS + EP_CHAIN_MAX_SLOTS) % EP_CHAIN_MAX_SLOTS;
    s->effect = s->chain_order[p];
    pthread_mutex_unlock(&s->lock);
}

void ep_sim_chain_get_state(ep_sim_t *s, ep_chain_state_t *o)
{
    if (!o) return;
    memset(o, 0, sizeof(*o));
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    o->chain_mode = s->chain_mode ? 1 : 0;
    float cpu = EP_CHAIN_CPU_BASE_PCT;
    for (int i = 0; i < EP_CHAIN_MAX_SLOTS; i++) {
        int e = s->chain_order[i];
        o->order[i] = e;
        o->enabled[i] = s->chain_on[e] ? 1 : 0;
        if (s->chain_mode) {
            if (s->chain_on[e]) { o->active_count++; cpu += g_cpu_pct[e]; }
        }
    }
    if (!s->chain_mode) {
        o->active_count = s->bypass ? 0 : 1;
        cpu += g_cpu_pct[s->effect];
    }
    o->focus_pos = chain_focus_pos_locked(s);
    o->focus_effect = s->effect;
    o->esp32_cpu_pct = cpu;
    o->latency_ms = 4.0f;
    pthread_mutex_unlock(&s->lock);
}

float ep_sim_get_effect_pot(ep_sim_t *s, int effect, int pot)
{
    if (!s || effect < 0 || effect >= EP_SIM_NUM_EFFECTS || pot < 0 || pot > 2) return 0.0f;
    pthread_mutex_lock(&s->lock);
    float v = s->pots[effect][pot];
    pthread_mutex_unlock(&s->lock);
    return v;
}

const char *ep_sim_effect_short_name(int index)
{
    if (index < 0 || index >= EP_SIM_NUM_EFFECTS) return "";
    return g_short_names[index];
}

float ep_sim_chain_effect_cpu_pct(int effect)
{
    if (effect < 0 || effect >= EP_SIM_NUM_EFFECTS) return 0.0f;
    return g_cpu_pct[effect];
}

/* ------------------------------------------------------------- offline render */
int ep_sim_render(ep_sim_t *s, float *out, int max_frames)
{
    if (!s || !out) return -1;
    pthread_mutex_lock(&s->lock);
    if (!s->audio || s->length == 0) { pthread_mutex_unlock(&s->lock); return -2; }
    int n = (int)s->length;
    if (n > max_frames) n = max_frames;
    /* fresh effect instance so the render starts from a clean state */
    const ep_effect_t *fx = g_fx[s->effect];
    void *saved = s->fx_state[s->effect];
    void *fresh = fx->init(&g_host);
    if (fresh) {
        for (int p = 0; p < (int)fx->param_count; p++)
            if (fx->get_param && fx->set_param) fx->set_param(fresh, p, fx->get_param(saved, p));
        s->fx_state[s->effect] = fresh;
    }
    int done = 0;
    while (done < n) {
        int m = n - done;
        if (m > (int)EP_BLOCK_DEFAULT) m = (int)EP_BLOCK_DEFAULT;
        float in[EP_BLOCK_DEFAULT];
        for (int i = 0; i < m; i++) in[i] = s->audio[done + i];
        process_locked(s, in, out + done, m);
        done += m;
    }
    if (fresh) { fx->deinit(fresh); s->fx_state[s->effect] = saved; }
    pthread_mutex_unlock(&s->lock);
    return n;
}

static void wr32(FILE *f, uint32_t v) { uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; fwrite(b, 1, 4, f); }
static void wr16(FILE *f, uint16_t v) { uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; fwrite(b, 1, 2, f); }

int ep_sim_render_wav(ep_sim_t *s, const char *path)
{
    if (!s || !path) return -1;
    pthread_mutex_lock(&s->lock);
    uint32_t len = s->length;
    pthread_mutex_unlock(&s->lock);
    if (len == 0) return -2;
    float *buf = (float *)malloc(len * sizeof(float));
    if (!buf) return -3;
    int n = ep_sim_render(s, buf, (int)len);
    if (n <= 0) { free(buf); return n; }
    FILE *f = fopen(path, "wb");
    if (!f) { free(buf); return -4; }
    uint32_t data_bytes = (uint32_t)n * 2u;
    fwrite("RIFF", 1, 4, f); wr32(f, 36 + data_bytes); fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f); wr32(f, 16); wr16(f, 1); wr16(f, 1);
    wr32(f, EP_SAMPLE_RATE); wr32(f, EP_SAMPLE_RATE * 2); wr16(f, 2); wr16(f, 16);
    fwrite("data", 1, 4, f); wr32(f, data_bytes);
    for (int i = 0; i < n; i++) {
        float v = buf[i];
        if (v > 1.0f) { v = 1.0f; }
        if (v < -1.0f) { v = -1.0f; }
        wr16(f, (uint16_t)(int16_t)lrintf(v * 32767.0f));
    }
    fclose(f);
    free(buf);
    return 0;
}
