/**
 * @file fx_analog_chorus.c
 * @brief Analog Chorus (Vintage / Warm / Bright) BBD chorus.
 *
 *   Pot 0: Rate   (0.2 .. 6.5 Hz)
 *   Pot 1: Depth  (0 .. 100%)
 *   Pot 2: Level  (dry/wet chorus blend 0 .. 100%)
 *   FS Left:  Mode   (Vintage -> Warm -> Bright)
 *   FS Right: Bright (warm BBD vs hi-fi sparkle)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CH_BUF_LEN 2048u
#define CH_BUF_MASK (CH_BUF_LEN - 1u)

typedef struct {
    const ep_host_t *host;
    float *buf;
    uint32_t wr;
    float lfo;
    float lp_y1, hp_x1, hp_y1;
    int mode;    /* 0=Vintage, 1=Warm, 2=Bright */
    bool bright;
    float peak;
} ch_t;

static void *ch_init(const ep_host_t *h)
{
    ch_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->buf = h->alloc(CH_BUF_LEN * sizeof(float), EP_ALLOC_INTERNAL);
    if (!s->buf) { h->release(s); return NULL; }
    memset(s->buf, 0, CH_BUF_LEN * sizeof(float));
    return s;
}

static void ch_deinit(void *st)
{
    ch_t *s = st;
    if (!s) return;
    if (s->buf) s->host->release(s->buf);
    s->host->release(s);
}

static inline float ch_read(const float *buf, uint32_t wr, float d)
{
    float pos = (float)wr - d;
    while (pos < 0.0f) pos += (float)CH_BUF_LEN;
    uint32_t i0 = ((uint32_t)pos) & CH_BUF_MASK;
    uint32_t i1 = (i0 + 1u) & CH_BUF_MASK;
    float f = pos - floorf(pos);
    return buf[i0] + f * (buf[i1] - buf[i0]);
}

static void ch_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    ch_t *s = st;
    float rate = 0.2f + 6.3f * pots[0] * pots[0];
    float depth = pots[1];
    float mix = pots[2];
    float dph = rate / (float)EP_SAMPLE_RATE;

    float fc_lp = s->bright ? 11000.0f : (s->mode == 0 ? 5200.0f : 8200.0f);
    float a_lp = 1.0f - expf(-(float)(2.0 * EP_PI) * fc_lp / (float)EP_SAMPLE_RATE);

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        s->buf[s->wr] = x;
        s->wr = (s->wr + 1u) & CH_BUF_MASK;

        s->lfo += dph;
        if (s->lfo >= 1.0f) s->lfo -= 1.0f;

        /* Triangle LFO for Vintage, Sine for Warm/Bright */
        float mod = (s->mode == 0)
            ? (1.0f - 4.0f * fabsf(s->lfo - 0.5f))
            : sinf((float)(2.0 * EP_PI) * s->lfo);

        float base_ms = (s->mode == 0) ? 7.5f : (s->mode == 1 ? 6.0f : 9.0f);
        float swing_ms = (1.2f + 4.2f * depth);
        float d1 = (base_ms + swing_ms * mod) * 48.0f;
        float wet = ch_read(s->buf, s->wr, d1);

        if (s->mode == 2) { /* Bright ensemble: second quadrature tap */
            float mod2 = cosf((float)(2.0 * EP_PI) * s->lfo);
            float d2 = (11.5f + swing_ms * 0.75f * mod2) * 48.0f;
            wet = 0.6f * wet + 0.4f * ch_read(s->buf, s->wr, d2);
        }

        /* BBD anti-alias warm lowpass + gentle bass HPF on wet */
        s->lp_y1 += a_lp * (wet - s->lp_y1);
        float hp = 0.985f * (s->hp_y1 + s->lp_y1 - s->hp_x1);
        s->hp_x1 = s->lp_y1; s->hp_y1 = hp;
        float w = (s->mode == 0) ? s->lp_y1 : hp;

        float y = x * (1.0f - 0.35f * mix) + w * (0.72f * mix);
        out[i] = tanhf(y);
        float ab = fabsf(out[i]);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void ch_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    ch_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->mode = (s->mode + 1) % 3;
    else if (fs == EP_FS_RIGHT) s->bright = !s->bright;
}

static void ch_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    ch_t *s = st;
    float wave = 0.5f + 0.5f * sinf((float)(2.0 * EP_PI) * s->lfo);
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float dist = fabsf((float)i / 7.0f - wave);
        uint8_t b = (uint8_t)(fmaxf(0.0f, 1.0f - dist * 3.0f) * 255.0f);
        leds[i] = (ep_led_rgb_t){ (uint8_t)(b / 4), (uint8_t)(b * 4 / 5), b };
    }
}

static void ch_status(void *st, ep_status_t *o)
{
    ch_t *s = st;
    static const char *const m[3] = { "Vintage", "Warm", "Bright" };
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Mode %s | Bright %s", m[s->mode], s->bright ? "ON" : "OFF");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void ch_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.2f Hz", 0.2f + 6.3f * v * v);
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t ch_get_param(void *st, int idx) { ch_t *s = st; return idx == 0 ? s->mode : (s->bright ? 1 : 0); }
static void ch_set_param(void *st, int idx, int32_t v)
{
    ch_t *s = st;
    if (idx == 0) s->mode = (v % 3 + 3) % 3;
    else s->bright = v != 0;
}

static const char *const ch_modes[] = { "Vintage", "Warm", "Bright" };
static const ep_param_desc_t ch_params[] = {
    { "Mode",   EP_PARAM_ENUM,   0, 2, 0, ch_modes, 3 },
    { "Bright", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.analog_chorus",
    .name = "Analog Chorus",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Rate", "Depth", "Level" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT, EP_POT_FMT_PERCENT },
    .fs_left_label = "Mode",
    .fs_right_label = "Bright",
    .params = ch_params,
    .param_count = 2,
    .init = ch_init,
    .deinit = ch_deinit,
    .process_block = ch_process,
    .on_footswitch = ch_fs,
    .update_leds = ch_leds,
    .get_status_text = ch_status,
    .format_pot = ch_fmt_pot,
    .get_param = ch_get_param,
    .set_param = ch_set_param,
};
