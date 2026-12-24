/**
 * @file fx_tremolo.c
 * @brief Opto Tremolo: smooth triangle-to-square wave morphing VCA/bias tremolo.
 *
 *   Pot 0: Rate   (0.5 .. 12.0 Hz)
 *   Pot 1: Wave   (Triangle -> Sine -> Trapezoid -> Square chop)
 *   Pot 2: Depth  (0 .. 100%)
 *   FS Left:  2x Rate (instant double-time chop)
 *   FS Right: Bias    (clean VCA vs warm vintage tube-bias tremolo)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const ep_host_t *host;
    float lfo;
    bool dbl_rate;
    bool bias_mode;
    float cur_gain;
    float peak;
} tr_t;

static void *tr_init(const ep_host_t *h)
{
    tr_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->cur_gain = 1.0f;
    return s;
}

static void tr_deinit(void *st) { tr_t *s = st; if (s) s->host->release(s); }

static void tr_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    tr_t *s = st;
    float rate = (0.5f + 11.5f * pots[0] * pots[0]) * (s->dbl_rate ? 2.0f : 1.0f);
    float wave = pots[1];
    float depth = pots[2];
    float dph = rate / (float)EP_SAMPLE_RATE;

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        s->lfo += dph;
        if (s->lfo >= 1.0f) s->lfo -= 1.0f;

        float tri = 1.0f - 2.0f * fabsf(2.0f * s->lfo - 1.0f); /* -1..+1 */
        float sqr = tanhf(tri * (1.2f + wave * 14.0f));        /* morphs tri -> sine -> hard square */
        float lfo01 = 0.5f + 0.5f * sqr;
        float g = 1.0f - depth * (1.0f - lfo01);
        /* De-click smoothing (~1.5 ms) */
        s->cur_gain += 0.015f * (g - s->cur_gain);

        float x = in[i];
        float y = x * s->cur_gain * (1.0f + 0.28f * depth);
        if (s->bias_mode) y = tanhf(y * 1.25f) * 0.92f;
        out[i] = y;
        float ab = fabsf(y);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void tr_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    tr_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->dbl_rate = !s->dbl_rate;
    else if (fs == EP_FS_RIGHT) s->bias_mode = !s->bias_mode;
}

static void tr_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    tr_t *s = st;
    uint8_t g = (uint8_t)(s->cur_gain * 240.0f);
    for (int i = 0; i < EP_NUM_LEDS; i++) leds[i] = (ep_led_rgb_t){ (uint8_t)(g / 6), g, (uint8_t)(g / 3) };
}

static void tr_status(void *st, ep_status_t *o)
{
    tr_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Rate %s | %s", s->dbl_rate ? "2x" : "1x", s->bias_mode ? "TUBE BIAS" : "VCA");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void tr_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.1f Hz", 0.5f + 11.5f * v * v);
    else if (pot == 1) snprintf(buf, len, "%s", v < 0.33f ? "TRI" : (v < 0.66f ? "SINE" : "SQR"));
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t tr_get_param(void *st, int idx) { tr_t *s = st; return idx == 0 ? (s->dbl_rate ? 1 : 0) : (s->bias_mode ? 1 : 0); }
static void tr_set_param(void *st, int idx, int32_t v) { tr_t *s = st; if (idx == 0) s->dbl_rate = v != 0; else s->bias_mode = v != 0; }

static const ep_param_desc_t tr_params[] = {
    { "2x Rate",   EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
    { "Tube Bias", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.tremolo",
    .name = "Opto Tremolo",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Rate", "Wave", "Depth" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT },
    .fs_left_label = "2x Rate",
    .fs_right_label = "Bias",
    .params = tr_params,
    .param_count = 2,
    .init = tr_init,
    .deinit = tr_deinit,
    .process_block = tr_process,
    .on_footswitch = tr_fs,
    .update_leds = tr_leds,
    .get_status_text = tr_status,
    .format_pot = tr_fmt_pot,
    .get_param = tr_get_param,
    .set_param = tr_set_param,
};
