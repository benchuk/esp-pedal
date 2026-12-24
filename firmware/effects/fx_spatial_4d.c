/**
 * @file fx_spatial_4d.c
 * @brief 4D Spatial chorus: dual counter-phase BBD lines
 *        cancel pitch wobble while creating iconic 4-button lush 3D dimension.
 *
 *   Pot 0: Mode  (Buttons 1 .. 4)
 *   Pot 1: Width (spatial depth)
 *   Pot 2: Mix   (dry/wet)
 *   FS Left:  Next Button (cycles Mode 1->2->3->4)
 *   FS Right: Studio      (Standard vs Studio Rack mode)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SP_BUF_LEN 2048u
#define SP_BUF_MASK (SP_BUF_LEN - 1u)

typedef struct {
    const ep_host_t *host;
    float *buf;
    uint32_t wr;
    float lfo;
    float ap1_z, ap2_z;
    int btn_offset;
    bool studio_voice;
    float peak;
} sp_t;

static void *sp_init(const ep_host_t *h)
{
    sp_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->buf = h->alloc(SP_BUF_LEN * sizeof(float), EP_ALLOC_INTERNAL);
    if (!s->buf) { h->release(s); return NULL; }
    memset(s->buf, 0, SP_BUF_LEN * sizeof(float));
    return s;
}

static void sp_deinit(void *st)
{
    sp_t *s = st;
    if (!s) return;
    if (s->buf) s->host->release(s->buf);
    s->host->release(s);
}

static inline float sp_read(const float *buf, uint32_t wr, float d)
{
    float pos = (float)wr - d;
    while (pos < 0.0f) pos += (float)SP_BUF_LEN;
    uint32_t i0 = ((uint32_t)pos) & SP_BUF_MASK;
    uint32_t i1 = (i0 + 1u) & SP_BUF_MASK;
    float f = pos - floorf(pos);
    return buf[i0] + f * (buf[i1] - buf[i0]);
}

static void sp_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    sp_t *s = st;
    int mode = ((int)(pots[0] * 3.99f) + s->btn_offset) & 3; /* 0..3 => Buttons 1..4 */
    static const float m_rate[4]  = { 0.42f, 0.58f, 0.85f, 1.35f };
    static const float m_depth[4] = { 1.4f,  2.2f,  3.1f,  4.2f  };

    float rate = m_rate[mode] * (s->studio_voice ? 1.15f : 1.0f);
    float swing = m_depth[mode] * (0.4f + 0.9f * pots[1]);
    float mix = pots[2];
    float dph = rate / (float)EP_SAMPLE_RATE;

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        s->buf[s->wr] = x;
        s->wr = (s->wr + 1u) & SP_BUF_MASK;

        s->lfo += dph;
        if (s->lfo >= 1.0f) s->lfo -= 1.0f;

        /* Triangle counter-phase LFOs cancel audible pitch warble */
        float tri = 1.0f - 4.0f * fabsf(s->lfo - 0.5f);
        float d_pos = (6.8f + swing * tri) * 48.0f;
        float d_neg = (8.6f - swing * tri) * 48.0f;
        float v1 = sp_read(s->buf, s->wr, d_pos);
        float v2 = sp_read(s->buf, s->wr, d_neg);

        /* Subtle 2-stage allpass spatial dispersion */
        float ap1 = -0.55f * v1 + s->ap1_z; s->ap1_z = v1 + 0.55f * ap1;
        float ap2 =  0.55f * v2 + s->ap2_z; s->ap2_z = v2 - 0.55f * ap2;
        float wet = 0.52f * (ap1 + ap2);

        float y = x * (1.0f - 0.25f * mix) + wet * (0.85f * mix);
        out[i] = tanhf(y);
        float ab = fabsf(out[i]);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void sp_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    sp_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->btn_offset = (s->btn_offset + 1) & 3;
    else if (fs == EP_FS_RIGHT) s->studio_voice = !s->studio_voice;
}

static void sp_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    sp_t *s = st;
    for (int i = 0; i < EP_NUM_LEDS; i++)
        leds[i] = (i % 2 == 0) ? (ep_led_rgb_t){ 170, 120, 255 } : (ep_led_rgb_t){ 80, 50, 150 };
    leds[s->btn_offset * 2] = (ep_led_rgb_t){ 255, 220, 255 };
}

static void sp_status(void *st, ep_status_t *o)
{
    sp_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Voice %s | Offset +%d", s->studio_voice ? "STUDIO" : "STANDARD", s->btn_offset);
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void sp_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    sp_t *s = st;
    if (pot == 0) snprintf(buf, len, "MODE %d", (((int)(v * 3.99f) + s->btn_offset) & 3) + 1);
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t sp_get_param(void *st, int idx) { sp_t *s = st; return idx == 0 ? s->btn_offset : (s->studio_voice ? 1 : 0); }
static void sp_set_param(void *st, int idx, int32_t v)
{
    sp_t *s = st;
    if (idx == 0) s->btn_offset = v & 3;
    else s->studio_voice = v != 0;
}

static const ep_param_desc_t sp_params[] = {
    { "Mode Offset", EP_PARAM_RANGE,  0, 3, 0, NULL, 0 },
    { "Studio",      EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.spatial_4d",
    .name = "4D Spatial",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Mode", "Width", "Mix" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT, EP_POT_FMT_PERCENT },
    .fs_left_label = "Next Mode",
    .fs_right_label = "Studio",
    .params = sp_params,
    .param_count = 2,
    .init = sp_init,
    .deinit = sp_deinit,
    .process_block = sp_process,
    .on_footswitch = sp_fs,
    .update_leds = sp_leds,
    .get_status_text = sp_status,
    .format_pot = sp_fmt_pot,
    .get_param = sp_get_param,
    .set_param = sp_set_param,
};
