/**
 * @file fx_flanger.c
 * @brief Short modulated comb-filter delay (flanger), 0.5 .. 8 ms sweep, with feedback.
 *
 * Pots : 1 Rate     - LFO speed 0.05 .. 8 Hz (log)
 *        2 Depth    - sweep width: from a fixed ~1 ms delay (0) to the full 0.5 .. 8 ms sweep (1)
 *        3 Feedback - regeneration -0.95 .. +0.95 (0.5 = no feedback; negative = hollow "inverse" jet)
 * Screen params: Wave  Sine / Triangle, Manual 0..100 (centre delay offset, classic "manual" knob)
 * FS_LEFT short : toggle sine / triangle LFO
 *
 * y[n] = x[n] + d[n],  d = delay line read at tau(t), written with x + fb * d
 * Fractional delay: linear interpolation. The delayed signal is gently low-passed in the
 * feedback loop to keep high feedback from screaming.
 * License: MIT
 */
#include "../sdk/esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define FL_LEN 512   /* > 8 ms * 48 kHz + margin */

typedef struct {
    const ep_host_t *host;
    float buf[FL_LEN];
    uint32_t wr;
    float phase;
    float lp;
    float rate_s, depth_s, fb_s;
    int   tri;
    int   manual;     /* 0..100 */
    float lfo_now;
} flg_t;

static inline float flush_dn(float v) { return (fabsf(v) < 1.0e-20f) ? 0.0f : v; }
static inline float safe(float v) { return isfinite(v) ? v : 0.0f; }

static void *fl_init(const ep_host_t *host)
{
    flg_t *s = (flg_t *)ep_alloc_internal(host, sizeof(flg_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    s->manual = 50;
    s->rate_s = -1.0f;
    return s;
}

static void fl_deinit(void *st) { flg_t *s = st; if (s) s->host->release(s); }

static float fl_rate_hz(float p) { return 0.05f * powf(8.0f / 0.05f, p); }

static inline float fl_read(const flg_t *s, float delay)
{
    float rp = (float)s->wr - delay;
    while (rp < 0.0f) rp += (float)FL_LEN;
    uint32_t i0 = (uint32_t)rp;
    if (i0 >= FL_LEN) i0 = 0;
    float fr = rp - (float)i0;
    uint32_t i1 = i0 + 1; if (i1 >= FL_LEN) i1 = 0;
    return s->buf[i0] + fr * (s->buf[i1] - s->buf[i0]);
}

static void fl_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *c)
{
    flg_t *s = st;
    const float fs = (float)EP_SAMPLE_RATE;
    if (s->rate_s < 0.0f) { s->rate_s = c->pot[0]; s->depth_s = c->pot[1]; s->fb_s = c->pot[2]; }
    const float dmin = 0.5f * 0.001f * fs;
    const float dmax = 8.0f * 0.001f * fs;
    float manual = ((float)s->manual - 50.0f) / 50.0f;   /* -1 .. 1 */

    for (uint32_t i = 0; i < n; i++) {
        s->rate_s  += 0.005f * (c->pot[0] - s->rate_s);
        s->depth_s += 0.01f * (c->pot[1] - s->depth_s);
        s->fb_s    += 0.01f * (c->pot[2] - s->fb_s);

        s->phase += fl_rate_hz(s->rate_s) / fs;
        if (s->phase >= 1.0f) s->phase -= 1.0f;
        float lfo;  /* 0 .. 1 */
        if (s->tri) lfo = (s->phase < 0.5f) ? 2.0f * s->phase : 2.0f - 2.0f * s->phase;
        else lfo = 0.5f - 0.5f * cosf(2.0f * (float)EP_PI * s->phase);
        s->lfo_now = lfo;

        /* sweep: depth scales how far the LFO moves between dmin and dmax; manual shifts centre */
        float centre = 0.5f + 0.35f * manual;
        float lo = centre - 0.5f * s->depth_s;
        float hi = centre + 0.5f * s->depth_s;
        if (lo < 0.0f) lo = 0.0f;
        if (hi > 1.0f) hi = 1.0f;
        float pos = lo + (hi - lo) * lfo;
        float dly = dmin + (dmax - dmin) * pos;

        float d = fl_read(s, dly);
        s->lp = flush_dn(s->lp + 0.6f * (d - s->lp));
        float fb = 1.9f * (s->fb_s - 0.5f);           /* -0.95 .. +0.95 */
        float x = safe(in[i]);
        float w = x + fb * s->lp;
        w = tanhf(w);                                   /* bounded feedback loop */
        s->buf[s->wr] = flush_dn(w);
        s->wr = (s->wr + 1) % FL_LEN;

        float y = 0.7f * (x + d);
        if (y > 1.0f) y = 1.0f; else if (y < -1.0f) y = -1.0f;
        out[i] = safe(y);
    }
}

static void fl_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    flg_t *s = st;
    if (fs == EP_FS_LEFT && ev == EP_FS_SHORT_PRESS) s->tri = !s->tri;
}

static void fl_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    flg_t *s = st;
    float p = s->lfo_now * 7.0f;
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float f = 1.0f - fabsf(p - (float)i); if (f < 0) f = 0;
        leds[i] = (ep_led_rgb_t){ (uint8_t)(40 * f), (uint8_t)(120 * f), (uint8_t)(255 * f) };
    }
}

static void fl_status(void *st, ep_status_t *o)
{
    flg_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "%s LFO %.2f Hz | Manual %d", s->tri ? "Triangle" : "Sine", fl_rate_hz(s->rate_s), s->manual);
}

static void fl_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.2f Hz", fl_rate_hz(v));
    else if (pot == 1) snprintf(buf, len, "%.0f %%", 100.0f * v);
    else snprintf(buf, len, "%+.0f %%", 190.0f * (v - 0.5f));
}

static int32_t fl_get_param(void *st, int idx) { flg_t *s = st; return idx == 0 ? s->tri : s->manual; }
static void fl_set_param(void *st, int idx, int32_t v)
{
    flg_t *s = st;
    if (idx == 0) s->tri = v != 0;
    else if (idx == 1) s->manual = v < 0 ? 0 : v > 100 ? 100 : (int)v;
}

static const char *const fl_wave_labels[] = { "Sine", "Triangle" };
static const ep_param_desc_t fl_params[] = {
    { "Wave",   EP_PARAM_ENUM,  0, 1,   0,  fl_wave_labels, 2 },
    { "Manual", EP_PARAM_RANGE, 0, 100, 50, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.flanger",
    .name = "Flanger",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Rate", "Depth", "Feedback" },
    .pot_fmt = { EP_POT_FMT_HZ, EP_POT_FMT_PERCENT, EP_POT_FMT_CUSTOM },
    .fs_left_label = "Wave",
    .fs_right_label = "-",
    .params = fl_params,
    .param_count = 2,
    .init = fl_init,
    .deinit = fl_deinit,
    .process_block = fl_process,
    .on_footswitch = fl_fs,
    .update_leds = fl_leds,
    .get_status_text = fl_status,
    .format_pot = fl_fmt_pot,
    .get_param = fl_get_param,
    .set_param = fl_set_param,
};
