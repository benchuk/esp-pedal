/**
 * @file fx_fuzz.c
 * @brief Vintage silicon / germanium fuzz for esp-pedal (hard clipping + bias/gate + tone).
 *
 * Pots : 1 Fuzz   - input gain into the clipper, ~8x .. ~250x (log)
 *        2 Tone   - tilt EQ: dark/bassy (0) .. bright/trebly (1), flat at 0.5
 *        3 Level  - output level, -60 dB .. +6 dB
 * Screen params (touchscreen):
 *        Bias  0..100  - clipping symmetry: 50 = symmetric silicon hard clip,
 *                        lower/higher = starved / asymmetric germanium-style clip + gating sputter
 *        Gate  0..100  - noise gate / sputter threshold after the clipper
 *        Mode  Silicon / Germanium - Ge adds softer knee, darker tone and more bias drift
 * FS_LEFT  short : toggle Silicon <-> Germanium
 * FS_RIGHT short : cycle Gate off / low / high
 *
 * Signal chain (48 kHz float):
 *   in -> HP 35 Hz -> 4x oversampled biased asymmetric clipper (2 cascaded stages)
 *      -> 4x decimator -> DC blocker -> gate -> tilt tone -> level -> out
 *
 * Real-time safe: no allocation outside init(), denormals flushed, NaN-safe.
 * License: MIT
 */
#include "../sdk/esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define OS 4
#define FIR_TAPS 31

typedef struct {
    const ep_host_t *host;
    float hp_x1, hp_y1, hp_a;
    float dc_x1, dc_y1;
    float up_hist[FIR_TAPS], dn_hist[FIR_TAPS], fir[FIR_TAPS];
    int   up_pos, dn_pos;
    float tone_lp, tone_a;
    float env;              /* gate envelope follower */
    float gate_gain;
    float fuzz_s, tone_s, level_s;
    int   bias;             /* 0..100 */
    int   gate;             /* 0..100 */
    int   germanium;        /* 0 silicon, 1 germanium */
    float peak_out;
} fz_t;

static inline float flush_dn(float v) { return (fabsf(v) < 1.0e-20f) ? 0.0f : v; }
static inline float safe(float v) { return isfinite(v) ? v : 0.0f; }

static void design_fir(float *h)
{
    const float fc = 0.1125f; /* 0.45 * fs/OS */
    float sum = 0.0f;
    for (int i = 0; i < FIR_TAPS; i++) {
        float m = (float)(i - (FIR_TAPS - 1) / 2);
        float s = (m == 0.0f) ? 2.0f * fc : sinf(2.0f * (float)EP_PI * fc * m) / ((float)EP_PI * m);
        float w = 0.54f - 0.46f * cosf(2.0f * (float)EP_PI * (float)i / (float)(FIR_TAPS - 1));
        h[i] = s * w;
        sum += h[i];
    }
    for (int i = 0; i < FIR_TAPS; i++) h[i] /= sum;
}

static void push(float *hist, int *pos, float v)
{
    hist[*pos] = v;
    *pos = (*pos + 1) % FIR_TAPS;
}

static float fir_dot(const float *h, const float *hist, int pos)
{
    float acc = 0.0f;
    int p = pos;
    for (int i = 0; i < FIR_TAPS; i++) {
        p = (p == 0) ? FIR_TAPS - 1 : p - 1;
        acc += h[i] * hist[p];
    }
    return acc;
}

/* Biased asymmetric clipper. pos_thr / neg_thr are the clipping thresholds for the
 * positive and negative halves; knee controls hardness (silicon = hard). */
static inline float fz_clip(float x, float pos_thr, float neg_thr, float knee)
{
    float thr = (x >= 0.0f) ? pos_thr : neg_thr;
    float u = x / thr;
    /* hard-ish clip: tanh with high slope, knee sets the rounding */
    float y = tanhf(u * knee) / tanhf(knee);
    return y * thr;
}

static void *fz_init(const ep_host_t *host)
{
    fz_t *s = (fz_t *)ep_alloc_internal(host, sizeof(fz_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    const float fs = (float)EP_SAMPLE_RATE;
    s->hp_a = expf(-2.0f * (float)EP_PI * 35.0f / fs);
    s->tone_a = expf(-2.0f * (float)EP_PI * 900.0f / fs);
    design_fir(s->fir);
    s->bias = 50;
    s->gate = 10;
    s->germanium = 0;
    s->gate_gain = 1.0f;
    s->fuzz_s = -1.0f;
    return s;
}

static void fz_deinit(void *st) { fz_t *s = st; if (s) s->host->release(s); }

static float fuzz_gain(float p) { return 8.0f * powf(250.0f / 8.0f, p); }

static void fz_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *c)
{
    fz_t *s = st;
    const float fs = (float)EP_SAMPLE_RATE;
    if (s->fuzz_s < 0.0f) { s->fuzz_s = c->pot[0]; s->tone_s = c->pot[1]; s->level_s = c->pot[2]; }
    const float smooth = 0.02f;

    float bias_n = ((float)s->bias - 50.0f) / 50.0f;       /* -1 .. +1 */
    if (s->germanium) bias_n = bias_n * 0.7f + 0.3f;       /* Ge: inherent asymmetry */
    float knee = s->germanium ? 2.2f : 6.0f;               /* Ge softer, Si hard */
    float pos_thr = 1.0f - 0.55f * (bias_n > 0.0f ? bias_n : 0.0f);
    float neg_thr = 1.0f + 0.55f * (bias_n < 0.0f ? bias_n : 0.0f);
    if (bias_n > 0.0f) neg_thr = 1.0f + 0.25f * bias_n;
    if (bias_n < 0.0f) pos_thr = 1.0f - 0.25f * bias_n;
    float dc_bias = 0.35f * bias_n;

    float gate_thr = (float)s->gate * 0.004f;             /* envelope threshold 0 .. 0.4 */
    if (s->germanium) gate_thr *= 1.5f;
    const float env_att = 1.0f - expf(-1.0f / (0.001f * fs));
    const float env_rel = 1.0f - expf(-1.0f / (0.040f * fs));

    float pout = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        s->fuzz_s  += smooth * (c->pot[0] - s->fuzz_s);
        s->tone_s  += smooth * (c->pot[1] - s->tone_s);
        s->level_s += smooth * (c->pot[2] - s->level_s);
        float gain = fuzz_gain(s->fuzz_s);

        float x = safe(in[i]);
        float hp = x - s->hp_x1 + s->hp_a * s->hp_y1;
        s->hp_x1 = x; s->hp_y1 = flush_dn(hp);

        /* 4x oversampled two-stage clipping */
        float y_os = 0.0f;
        for (int k = 0; k < OS; k++) {
            float u = (k == 0) ? hp * (float)OS : 0.0f;
            push(s->up_hist, &s->up_pos, u);
            float up = fir_dot(s->fir, s->up_hist, s->up_pos) * (float)OS;
            float c1 = fz_clip(gain * 0.25f * up + dc_bias, pos_thr, neg_thr, knee);
            float c2 = fz_clip(3.0f * c1 - dc_bias * 0.5f, pos_thr, neg_thr, knee * 1.5f);
            push(s->dn_hist, &s->dn_pos, c2);
            if (k == OS - 1) y_os = fir_dot(s->fir, s->dn_hist, s->dn_pos);
        }

        /* DC blocker */
        float dc = y_os - s->dc_x1 + 0.995f * s->dc_y1;
        s->dc_x1 = y_os; s->dc_y1 = flush_dn(dc);

        /* gate / sputter: envelope of the (dry) input, so dying notes sputter out */
        float ax = fabsf(hp);
        s->env += ((ax > s->env) ? env_att : env_rel) * (ax - s->env);
        s->env = flush_dn(s->env);
        float g_t = 1.0f;
        if (gate_thr > 0.0f && s->env < gate_thr) {
            float r = s->env / gate_thr;
            g_t = r * r;                                   /* smooth, sputtery close */
        }
        s->gate_gain += 0.01f * (g_t - s->gate_gain);
        float y = dc * s->gate_gain;

        /* tilt tone around 900 Hz: tone<0.5 cuts treble, tone>0.5 cuts bass */
        s->tone_lp = flush_dn((1.0f - s->tone_a) * y + s->tone_a * s->tone_lp);
        float lo = s->tone_lp, hi = y - lo;
        float t = s->tone_s;
        float gl = (t < 0.5f) ? 1.0f : 1.0f - 1.6f * (t - 0.5f);
        float gh = (t > 0.5f) ? 1.0f : 0.2f + 1.6f * t;
        if (s->germanium) gh *= 0.7f;                      /* Ge is darker */
        y = gl * lo + gh * hi;

        float lvl = (s->level_s <= 0.001f) ? 0.0f : powf(10.0f, (-60.0f + 66.0f * s->level_s) / 20.0f);
        y *= lvl * 0.8f;
        if (y > 1.0f) y = 1.0f; else if (y < -1.0f) y = -1.0f;
        y = safe(y);
        out[i] = y;
        float ay = fabsf(y); if (ay > pout) pout = ay;
    }
    s->peak_out = pout > s->peak_out ? pout : s->peak_out * 0.995f;
}

static void fz_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    fz_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->germanium = !s->germanium;
    else if (fs == EP_FS_RIGHT) s->gate = (s->gate < 10) ? 10 : (s->gate < 40) ? 40 : 0;
}

static void fz_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    fz_t *s = st;
    float db = 20.0f * log10f(s->peak_out + 1e-9f);
    float norm = (db + 60.0f) / 60.0f;
    if (norm < 0.0f) { norm = 0.0f; }
    if (norm > 1.0f) { norm = 1.0f; }
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float f = norm * 8.0f - (float)i; if (f < 0) f = 0; if (f > 1) f = 1;
        leds[i].r = (uint8_t)(255 * f); leds[i].g = (uint8_t)(60 * f); leds[i].b = (uint8_t)(200 * f);
    }
}

static void fz_status(void *st, ep_status_t *o)
{
    fz_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "%s | Bias %d | Gate %d", s->germanium ? "Germanium" : "Silicon", s->bias, s->gate);
    o->level_db = 20.0f * log10f(s->peak_out + 1e-9f);
}

static void fz_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.0fx", fuzz_gain(v));
    else if (pot == 1) snprintf(buf, len, "%.0f %%", 100.0f * v);
    else snprintf(buf, len, "%.1f dB", v <= 0.001f ? -99.0f : -60.0f + 66.0f * v);
}

static const char *const fz_mode_labels[] = { "Silicon", "Germanium" };
static const ep_param_desc_t fz_params[] = {
    { "Bias", EP_PARAM_RANGE,  0, 100, 50, NULL, 0 },
    { "Gate", EP_PARAM_RANGE,  0, 100, 10, NULL, 0 },
    { "Mode", EP_PARAM_ENUM,   0, 1,   0,  fz_mode_labels, 2 },
};

static int32_t fz_get_param(void *st, int idx)
{
    fz_t *s = st;
    return idx == 0 ? s->bias : idx == 1 ? s->gate : s->germanium;
}

static void fz_set_param(void *st, int idx, int32_t v)
{
    fz_t *s = st;
    if (idx == 0) s->bias = v < 0 ? 0 : v > 100 ? 100 : (int)v;
    else if (idx == 1) s->gate = v < 0 ? 0 : v > 100 ? 100 : (int)v;
    else if (idx == 2) s->germanium = v != 0;
}

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.fuzz",
    .name = "Fuzz",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Drive",
    .pot_names = { "Fuzz", "Tone", "Level" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT, EP_POT_FMT_DB },
    .fs_left_label = "Si/Ge",
    .fs_right_label = "Gate",
    .params = fz_params,
    .param_count = 3,
    .init = fz_init,
    .deinit = fz_deinit,
    .process_block = fz_process,
    .on_footswitch = fz_fs,
    .update_leds = fz_leds,
    .get_status_text = fz_status,
    .format_pot = fz_fmt_pot,
    .get_param = fz_get_param,
    .set_param = fz_set_param,
};
