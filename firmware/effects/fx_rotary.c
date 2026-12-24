/**
 * @file fx_rotary.c
 * @brief Rotary Cab: dual-rotor rotary speaker simulation with
 *        800 Hz crossover, Doppler FM + AM horn & bass drum, mechanical inertia
 *        Slow/Fast speed ramp, Brake, and warm tube preamp Drive.
 *
 *   Pot 0: Speed   (Slow/Fast rate scaling)
 *   Pot 1: Balance (Bass Drum <-> Treble Horn mix)
 *   Pot 2: Drive   (rotary tube preamp warmth)
 *   FS Left:  Fast/Slow (mechanical rotor acceleration/deceleration)
 *   FS Right: Brake     (brakes rotors smoothly to stop)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define RT_BUF_LEN 1024u
#define RT_BUF_MASK (RT_BUF_LEN - 1u)

typedef struct {
    const ep_host_t *host;
    float *hbuf;
    uint32_t wr;
    float lp_y1, lp_y2;
    float horn_hz, drum_hz;
    float horn_ph, drum_ph;
    bool fast;
    bool brake;
    float peak;
} rt_t;

static void *rt_init(const ep_host_t *h)
{
    rt_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->hbuf = h->alloc(RT_BUF_LEN * sizeof(float), EP_ALLOC_INTERNAL);
    if (!s->hbuf) { h->release(s); return NULL; }
    memset(s->hbuf, 0, RT_BUF_LEN * sizeof(float));
    s->horn_hz = 0.8f;
    s->drum_hz = 0.7f;
    return s;
}

static void rt_deinit(void *st)
{
    rt_t *s = st;
    if (!s) return;
    if (s->hbuf) s->host->release(s->hbuf);
    s->host->release(s);
}

static inline float rt_read(const float *buf, uint32_t wr, float d)
{
    float pos = (float)wr - d;
    while (pos < 0.0f) pos += (float)RT_BUF_LEN;
    uint32_t i0 = ((uint32_t)pos) & RT_BUF_MASK;
    uint32_t i1 = (i0 + 1u) & RT_BUF_MASK;
    float f = pos - floorf(pos);
    return buf[i0] + f * (buf[i1] - buf[i0]);
}

static void rt_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    rt_t *s = st;
    float scale = 0.55f + 1.15f * pots[0];
    float bal = pots[1];
    float drv = 1.0f + 5.5f * pots[2] * pots[2];

    float tgt_horn = s->brake ? 0.0f : (s->fast ? 6.6f : 0.85f) * scale;
    float tgt_drum = s->brake ? 0.0f : (s->fast ? 5.4f : 0.68f) * scale;
    /* Realistic mechanical rotor inertia: horn spins up faster than heavy bass drum */
    float k_horn = 1.0f / (1.1f * (float)EP_SAMPLE_RATE);
    float k_drum = 1.0f / (2.5f * (float)EP_SAMPLE_RATE);
    float a_xo = 1.0f - expf(-(float)(2.0 * EP_PI) * 800.0f / (float)EP_SAMPLE_RATE);

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        /* Warm rotary tube preamp drive */
        float x = tanhf(in[i] * drv) * (0.95f / (0.65f + 0.35f * sqrtf(drv)));

        /* 2-pole 800 Hz crossover */
        s->lp_y1 += a_xo * (x - s->lp_y1);
        s->lp_y2 += a_xo * (s->lp_y1 - s->lp_y2);
        float bass = s->lp_y2;
        float treb = x - bass;

        s->hbuf[s->wr] = treb;
        s->wr = (s->wr + 1u) & RT_BUF_MASK;

        s->horn_hz += k_horn * (tgt_horn - s->horn_hz);
        s->drum_hz += k_drum * (tgt_drum - s->drum_hz);
        s->horn_ph += s->horn_hz / (float)EP_SAMPLE_RATE; if (s->horn_ph >= 1.0f) s->horn_ph -= 1.0f;
        s->drum_ph += s->drum_hz / (float)EP_SAMPLE_RATE; if (s->drum_ph >= 1.0f) s->drum_ph -= 1.0f;

        float h_sin = sinf((float)(2.0 * EP_PI) * s->horn_ph);
        float h_cos = cosf((float)(2.0 * EP_PI) * s->horn_ph);
        float d_sin = sinf((float)(2.0 * EP_PI) * s->drum_ph);

        /* Treble horn Doppler FM + directional AM */
        float hd = (2.8f + 1.35f * h_sin) * 48.0f;
        float horn_out = rt_read(s->hbuf, s->wr, hd) * (0.68f + 0.32f * h_cos);
        /* Bass drum warmer AM */
        float drum_out = bass * (0.76f + 0.24f * d_sin);

        float y = drum_out * (1.15f - 0.55f * bal) + horn_out * (0.55f + 0.75f * bal);
        out[i] = tanhf(y);
        float ab = fabsf(out[i]);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void rt_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    rt_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) { s->brake = false; s->fast = !s->fast; }
    else if (fs == EP_FS_RIGHT) s->brake = !s->brake;
}

static void rt_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    rt_t *s = st;
    int idx = ((int)(s->horn_ph * 8.0f)) & 7;
    for (int i = 0; i < EP_NUM_LEDS; i++) leds[i] = (ep_led_rgb_t){ 12, 10, 18 };
    leds[idx] = s->fast ? (ep_led_rgb_t){ 255, 110, 210 } : (ep_led_rgb_t){ 100, 180, 255 };
}

static void rt_status(void *st, ep_status_t *o)
{
    rt_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Rotor %s | %.1f Hz", s->brake ? "BRAKE" : (s->fast ? "FAST" : "SLOW"), s->horn_hz);
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void rt_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    rt_t *s = st;
    if (pot == 0) snprintf(buf, len, "%.1f Hz", (s->fast ? 6.6f : 0.85f) * (0.55f + 1.15f * v));
    else if (pot == 1) snprintf(buf, len, "%d/%d", (int)((1.0f - v) * 100.0f), (int)(v * 100.0f));
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t rt_get_param(void *st, int idx) { rt_t *s = st; return idx == 0 ? (s->fast ? 1 : 0) : (s->brake ? 1 : 0); }
static void rt_set_param(void *st, int idx, int32_t v)
{
    rt_t *s = st;
    if (idx == 0) { s->brake = false; s->fast = v != 0; }
    else s->brake = v != 0;
}

static const ep_param_desc_t rt_params[] = {
    { "Fast Speed", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
    { "Brake",      EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.rotary",
    .name = "Rotary Cab",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Speed", "Balance", "Drive" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT },
    .fs_left_label = "Fast/Slow",
    .fs_right_label = "Brake",
    .params = rt_params,
    .param_count = 2,
    .init = rt_init,
    .deinit = rt_deinit,
    .process_block = rt_process,
    .on_footswitch = rt_fs,
    .update_leds = rt_leds,
    .get_status_text = rt_status,
    .format_pot = rt_fmt_pot,
    .get_param = rt_get_param,
    .set_param = rt_set_param,
};
