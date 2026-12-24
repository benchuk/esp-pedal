/**
 * @file fx_vibrato.c
 * @brief Pitch Vibrato: true 100% wet pitch vibrato with expressive Rise Time swell.
 *
 *   Pot 0: Rate  (0.5 .. 10.0 Hz)
 *   Pot 1: Depth (pitch modulation width)
 *   Pot 2: Rise  (0 .. 1.5 s swell ramp)
 *   FS Left:  Swell  (retriggers Rise Time ramp)
 *   FS Right: Custom (Standard vs Custom deeper pitch sweep)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define VB_BUF_LEN 2048u
#define VB_BUF_MASK (VB_BUF_LEN - 1u)

typedef struct {
    const ep_host_t *host;
    float *buf;
    uint32_t wr;
    float lfo;
    float ramp;
    bool custom_mode;
    float peak;
} vb_t;

static void *vb_init(const ep_host_t *h)
{
    vb_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->buf = h->alloc(VB_BUF_LEN * sizeof(float), EP_ALLOC_INTERNAL);
    if (!s->buf) { h->release(s); return NULL; }
    memset(s->buf, 0, VB_BUF_LEN * sizeof(float));
    s->ramp = 1.0f;
    return s;
}

static void vb_deinit(void *st)
{
    vb_t *s = st;
    if (!s) return;
    if (s->buf) s->host->release(s->buf);
    s->host->release(s);
}

static inline float vb_read_cubic(const float *buf, uint32_t wr, float d)
{
    float pos = (float)wr - d;
    while (pos < 0.0f) pos += (float)VB_BUF_LEN;
    uint32_t i1 = ((uint32_t)pos) & VB_BUF_MASK;
    uint32_t i0 = (i1 - 1u) & VB_BUF_MASK;
    uint32_t i2 = (i1 + 1u) & VB_BUF_MASK;
    uint32_t i3 = (i1 + 2u) & VB_BUF_MASK;
    float t = pos - floorf(pos);
    float y0 = buf[i0], y1 = buf[i1], y2 = buf[i2], y3 = buf[i3];
    float c0 = y1;
    float c1 = 0.5f * (y2 - y0);
    float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

static void vb_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    vb_t *s = st;
    float rate = 0.5f + 9.5f * pots[0] * pots[0];
    float depth = pots[1] * (s->custom_mode ? 1.45f : 1.0f);
    float rise_sec = 0.02f + 1.48f * pots[2];
    float dramp = 1.0f / (rise_sec * (float)EP_SAMPLE_RATE);
    float dph = rate / (float)EP_SAMPLE_RATE;

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        s->buf[s->wr] = in[i];
        s->wr = (s->wr + 1u) & VB_BUF_MASK;

        s->lfo += dph; if (s->lfo >= 1.0f) s->lfo -= 1.0f;
        if (s->ramp < 1.0f) { s->ramp += dramp; if (s->ramp > 1.0f) s->ramp = 1.0f; }

        float mod = sinf((float)(2.0 * EP_PI) * s->lfo);
        float d_ms = 6.5f + (3.8f * depth * s->ramp) * mod;
        float y = vb_read_cubic(s->buf, s->wr, d_ms * 48.0f);
        out[i] = y;
        float ab = fabsf(y);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void vb_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    vb_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->ramp = 0.0f;
    else if (fs == EP_FS_RIGHT) s->custom_mode = !s->custom_mode;
}

static void vb_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    vb_t *s = st;
    float p = 0.5f + 0.5f * sinf((float)(2.0 * EP_PI) * s->lfo);
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float d = fabsf((float)i / 7.0f - p);
        uint8_t b = (uint8_t)(fmaxf(0.0f, 1.0f - d * 2.8f) * 255.0f * s->ramp);
        leds[i] = (ep_led_rgb_t){ (uint8_t)(b / 5), (uint8_t)(b * 4 / 5), b };
    }
}

static void vb_status(void *st, ep_status_t *o)
{
    vb_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Voice %s | Swell %d%%", s->custom_mode ? "CUSTOM" : "STD", (int)(s->ramp * 100.0f));
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void vb_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.1f Hz", 0.5f + 9.5f * v * v);
    else if (pot == 2) snprintf(buf, len, "%.2f s", 0.02f + 1.48f * v);
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t vb_get_param(void *st, int idx) { vb_t *s = st; return idx == 0 ? (s->custom_mode ? 1 : 0) : (int32_t)(s->ramp * 100.0f); }
static void vb_set_param(void *st, int idx, int32_t v)
{
    vb_t *s = st;
    if (idx == 0) s->custom_mode = v != 0;
    else if (idx == 1) s->ramp = 0.0f;
}

static const ep_param_desc_t vb_params[] = {
    { "Custom",      EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.vibrato",
    .name = "Pitch Vibrato",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Rate", "Depth", "Rise" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT, EP_POT_FMT_CUSTOM },
    .fs_left_label = "Swell",
    .fs_right_label = "Custom",
    .params = vb_params,
    .param_count = 1,
    .init = vb_init,
    .deinit = vb_deinit,
    .process_block = vb_process,
    .on_footswitch = vb_fs,
    .update_leds = vb_leds,
    .get_status_text = vb_status,
    .format_pot = vb_fmt_pot,
    .get_param = vb_get_param,
    .set_param = vb_set_param,
};
