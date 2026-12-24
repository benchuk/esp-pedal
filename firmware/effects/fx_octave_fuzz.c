/**
 * @file fx_octave_fuzz.c
 * @brief Classic octave-up fuzz: full-wave rectifier octave + fuzz blend.
 *
 * Pots : 1 Fuzz    - gain into the fuzz clipper, ~6x .. ~200x (log)
 *        2 Octave  - blend of the octave-up (rectified) signal into the fuzz: 0 = fuzz only, 1 = octave only
 *        3 Level   - output level, -60 dB .. +6 dB
 * Screen param: Voice 0..100 - rectifier tracking: higher = octave follows the pick attack
 *               more aggressively (gated octave), lower = smoother octave.
 * FS_LEFT short : toggle octave voice smooth / gated
 *
 * How the octave is made (octave-up fuzz principle):
 *   the guitar is split into a fuzz path and a full-wave-rectified path. Rectifying
 *   |x| of a periodic waveform doubles its fundamental frequency -> one octave up.
 *   The octave only sounds clean on single notes; the rectifier output is high-passed
 *   (removes the DC of |x|), lightly compressed by a soft knee and then fuzzed.
 *
 * Signal chain:
 *   in -> HP 60 Hz -+-> fuzz path:    4x OS asymmetric hard clip -------------+
 *                   +-> octave path: |x| -> DC block -> HP 150 Hz -> 4x OS clip-+-> blend -> tone LP 5 kHz -> level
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
    float rect_dc_x1, rect_dc_y1;
    float oct_hp_x1, oct_hp_y1, oct_hp_a;
    float dc_x1, dc_y1;
    float up_f[FIR_TAPS], dn_f[FIR_TAPS], up_o[FIR_TAPS], dn_o[FIR_TAPS], fir[FIR_TAPS];
    int   up_f_pos, dn_f_pos, up_o_pos, dn_o_pos;
    float lp, lp_a;
    float oct_env;
    float fuzz_s, oct_s, level_s;
    int   voice;       /* 0..100 */
    int   gated;
    float peak_out;
} of_t;

static inline float flush_dn(float v) { return (fabsf(v) < 1.0e-20f) ? 0.0f : v; }
static inline float safe(float v) { return isfinite(v) ? v : 0.0f; }

static void design_fir(float *h)
{
    const float fc = 0.1125f;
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

static void push(float *hist, int *pos, float v) { hist[*pos] = v; *pos = (*pos + 1) % FIR_TAPS; }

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

static void *of_init(const ep_host_t *host)
{
    of_t *s = (of_t *)ep_alloc_internal(host, sizeof(of_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    const float fs = (float)EP_SAMPLE_RATE;
    s->hp_a = expf(-2.0f * (float)EP_PI * 60.0f / fs);
    s->oct_hp_a = expf(-2.0f * (float)EP_PI * 150.0f / fs);
    s->lp_a = expf(-2.0f * (float)EP_PI * 5000.0f / fs);
    design_fir(s->fir);
    s->voice = 50;
    s->fuzz_s = -1.0f;
    return s;
}

static void of_deinit(void *st) { of_t *s = st; if (s) s->host->release(s); }

static float of_gain(float p) { return 6.0f * powf(200.0f / 6.0f, p); }

static void of_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *c)
{
    of_t *s = st;
    const float fs = (float)EP_SAMPLE_RATE;
    if (s->fuzz_s < 0.0f) { s->fuzz_s = c->pot[0]; s->oct_s = c->pot[1]; s->level_s = c->pot[2]; }
    const float smooth = 0.02f;
    const float env_rel = expf(-1.0f / (0.060f * fs));
    float pout = 0.0f;

    for (uint32_t i = 0; i < n; i++) {
        s->fuzz_s  += smooth * (c->pot[0] - s->fuzz_s);
        s->oct_s   += smooth * (c->pot[1] - s->oct_s);
        s->level_s += smooth * (c->pot[2] - s->level_s);
        float gain = of_gain(s->fuzz_s);

        float x = safe(in[i]);
        float hp = x - s->hp_x1 + s->hp_a * s->hp_y1;
        s->hp_x1 = x; s->hp_y1 = flush_dn(hp);

        /* full-wave rectifier -> octave up */
        float r = fabsf(hp);
        float rd = r - s->rect_dc_x1 + 0.999f * s->rect_dc_y1;   /* remove DC of |x| */
        s->rect_dc_x1 = r; s->rect_dc_y1 = flush_dn(rd);
        float oh = rd - s->oct_hp_x1 + s->oct_hp_a * s->oct_hp_y1;
        s->oct_hp_x1 = rd; s->oct_hp_y1 = flush_dn(oh);

        /* octave envelope tracking (gate-like voice) */
        float ar = fabsf(hp);
        s->oct_env = (ar > s->oct_env) ? ar : s->oct_env * env_rel;
        s->oct_env = flush_dn(s->oct_env);
        float track = 1.0f;
        if (s->gated) {
            float v = (float)s->voice / 100.0f;
            float e = s->oct_env / 0.15f; if (e > 1.0f) e = 1.0f;
            track = (1.0f - v) + v * e;
        }
        float oct_in = oh * 2.2f * track;

        /* 4x oversampled clipping of both paths */
        float fz_os = 0.0f, oc_os = 0.0f;
        for (int k = 0; k < OS; k++) {
            float uf = (k == 0) ? hp * (float)OS : 0.0f;
            float uo = (k == 0) ? oct_in * (float)OS : 0.0f;
            push(s->up_f, &s->up_f_pos, uf);
            push(s->up_o, &s->up_o_pos, uo);
            float upf = fir_dot(s->fir, s->up_f, s->up_f_pos) * (float)OS;
            float upo = fir_dot(s->fir, s->up_o, s->up_o_pos) * (float)OS;
            float cf = tanhf(gain * 0.3f * upf + 0.12f) - tanhf(0.12f);
            cf = tanhf(2.5f * cf);
            float co = tanhf(gain * 0.35f * upo);
            co = tanhf(2.0f * co);
            push(s->dn_f, &s->dn_f_pos, cf);
            push(s->dn_o, &s->dn_o_pos, co);
            if (k == OS - 1) {
                fz_os = fir_dot(s->fir, s->dn_f, s->dn_f_pos);
                oc_os = fir_dot(s->fir, s->dn_o, s->dn_o_pos);
            }
        }

        float b = s->oct_s;
        float y = (1.0f - b) * fz_os + b * 1.15f * oc_os;

        /* DC blocker */
        float dc = y - s->dc_x1 + 0.995f * s->dc_y1;
        s->dc_x1 = y; s->dc_y1 = flush_dn(dc);

        s->lp = flush_dn((1.0f - s->lp_a) * dc + s->lp_a * s->lp);
        y = s->lp;

        float lvl = (s->level_s <= 0.001f) ? 0.0f : powf(10.0f, (-60.0f + 66.0f * s->level_s) / 20.0f);
        y *= lvl * 0.85f;
        if (y > 1.0f) y = 1.0f; else if (y < -1.0f) y = -1.0f;
        y = safe(y);
        out[i] = y;
        float ay = fabsf(y); if (ay > pout) pout = ay;
    }
    s->peak_out = pout > s->peak_out ? pout : s->peak_out * 0.995f;
}

static void of_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    of_t *s = st;
    if (fs == EP_FS_LEFT && ev == EP_FS_SHORT_PRESS) s->gated = !s->gated;
}

static void of_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    of_t *s = st;
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float f = s->oct_s * 8.0f - (float)i; if (f < 0) f = 0; if (f > 1) f = 1;
        leds[i].r = (uint8_t)(255 * f); leds[i].g = (uint8_t)(140 * f); leds[i].b = 0;
    }
}

static void of_status(void *st, ep_status_t *o)
{
    of_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Octave %s | Voice %s", s->oct_s > 0.5f ? "UP" : "blend", s->gated ? "gated" : "smooth");
    o->level_db = 20.0f * log10f(s->peak_out + 1e-9f);
}

static void of_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.0fx", of_gain(v));
    else if (pot == 1) snprintf(buf, len, "%.0f %%", 100.0f * v);
    else snprintf(buf, len, "%.1f dB", v <= 0.001f ? -99.0f : -60.0f + 66.0f * v);
}

static int32_t of_get_param(void *st, int idx) { of_t *s = st; return idx == 0 ? s->voice : s->gated; }
static void of_set_param(void *st, int idx, int32_t v)
{
    of_t *s = st;
    if (idx == 0) s->voice = v < 0 ? 0 : v > 100 ? 100 : (int)v;
    else if (idx == 1) s->gated = v != 0;
}

static const ep_param_desc_t of_params[] = {
    { "Voice", EP_PARAM_RANGE,  0, 100, 50, NULL, 0 },
    { "Gated", EP_PARAM_TOGGLE, 0, 1,   0,  NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.octave_fuzz",
    .name = "Octave Fuzz",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Drive",
    .pot_names = { "Fuzz", "Octave", "Level" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT, EP_POT_FMT_DB },
    .fs_left_label = "Voice",
    .fs_right_label = "-",
    .params = of_params,
    .param_count = 2,
    .init = of_init,
    .deinit = of_deinit,
    .process_block = of_process,
    .on_footswitch = of_fs,
    .update_leds = of_leds,
    .get_status_text = of_status,
    .format_pot = of_fmt_pot,
    .get_param = of_get_param,
    .set_param = of_set_param,
};
