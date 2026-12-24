/**
 * @file fx_asym_drive.c
 * @brief Asym Drive circuit model: asymmetric 3-diode clipping
 *        (2 series diodes + 1 anti-parallel -> even-order 2nd harmonics & upper-mid bite),
 *        tight low-end input HPF, and classic asymmetric-overdrive tone stack.
 *
 *   Pot 0: Drive  (asymmetric op-amp feedback gain)
 *   Pot 1: Tone   (750 Hz .. 4.8 kHz with upper-mid presence)
 *   Pot 2: Level  (output volume)
 *   FS Left:  Asym/Sym (Stock 3-diode Asymmetric vs Modded Symmetric)
 *   FS Right: Tight    (extra bass cut for high-gain amp pushing)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const ep_host_t *host;
    float hp_x1, hp_y1;
    float lp_y1;
    float mid_z1, mid_z2;
    float dc_x1, dc_y1;
    bool asym;
    bool tight;
    float peak;
} ad_t;

static void *ad_init(const ep_host_t *h)
{
    ad_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->asym = true;
    return s;
}

static void ad_deinit(void *st) { ad_t *s = st; if (s) s->host->release(s); }

static inline float ad_asym_clip(float x, bool asym)
{
    if (!asym) return tanhf(x);
    /* Asymmetric 2-vs-1 silicon diode curve: positive clips softer/higher, negative clips earlier */
    if (x >= 0.0f) return 1.18f * tanhf(x * 0.78f);
    return 0.86f * tanhf(x * 1.18f);
}

static void ad_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    ad_t *s = st;
    float drive = 1.8f + 38.0f * pots[0] * pots[0];
    float fc_hp = s->tight ? 220.0f : 135.0f;
    float rc_hp = 1.0f / ((float)(2.0 * EP_PI) * fc_hp);
    float dt = 1.0f / (float)EP_SAMPLE_RATE;
    float a_hp = rc_hp / (rc_hp + dt);

    float fc_tone = 750.0f * powf(4800.0f / 750.0f, pots[1]);
    float a_lp = 1.0f - expf(-(float)(2.0 * EP_PI) * fc_tone * dt);
    float lvl = pots[2] * 1.35f;

    /* Presence peaking shelf around 1.6 kHz (signature asymmetric-drive grit) */
    float w0 = (float)(2.0 * EP_PI) * 1650.0f * dt;
    float cs = cosf(w0), sn = sinf(w0);
    float alpha = sn / (2.0f * 1.1f);
    float A = 1.18f + 0.25f * pots[1];
    float b0 = (1.0f + alpha * A) / (1.0f + alpha / A);
    float b1 = (-2.0f * cs) / (1.0f + alpha / A);
    float b2 = (1.0f - alpha * A) / (1.0f + alpha / A);
    float a1 = (-2.0f * cs) / (1.0f + alpha / A);
    float a2 = (1.0f - alpha / A) / (1.0f + alpha / A);

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        float hp = a_hp * (s->hp_y1 + x - s->hp_x1);
        s->hp_x1 = x; s->hp_y1 = hp;

        /* Non-inverting op-amp stage: dry signal summed with clipped gain stage */
        float c = ad_asym_clip(hp * drive, s->asym) * 0.62f + x * 0.14f;

        /* DC blocker removes asymmetric clipping DC offset */
        float dc = c - s->dc_x1 + 0.996f * s->dc_y1;
        s->dc_x1 = c; s->dc_y1 = dc;

        /* Presence EQ + Tone LPF */
        float m = b0 * dc + s->mid_z1;
        s->mid_z1 = b1 * dc - a1 * m + s->mid_z2;
        s->mid_z2 = b2 * dc - a2 * m;

        s->lp_y1 += a_lp * (m - s->lp_y1);
        float y = tanhf(s->lp_y1 * lvl);
        out[i] = y;
        float ab = fabsf(y);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void ad_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    ad_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->asym = !s->asym;
    else if (fs == EP_FS_RIGHT) s->tight = !s->tight;
}

static void ad_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    ad_t *s = st;
    int lit = (int)(s->peak * 8.0f);
    for (int i = 0; i < EP_NUM_LEDS; i++)
        leds[i] = (i < lit) ? (ep_led_rgb_t){ 255, 215, 20 } : (ep_led_rgb_t){ 22, 18, 2 };
}

static void ad_status(void *st, ep_status_t *o)
{
    ad_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Clip %s | Tight %s", s->asym ? "ASYM" : "SYM", s->tight ? "ON" : "OFF");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void ad_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.1fx", 1.8f + 38.0f * v * v);
    else if (pot == 1) snprintf(buf, len, "%.0f Hz", 750.0f * powf(4800.0f / 750.0f, v));
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t ad_get_param(void *st, int idx) { ad_t *s = st; return idx == 0 ? (s->asym ? 1 : 0) : (s->tight ? 1 : 0); }
static void ad_set_param(void *st, int idx, int32_t v) { ad_t *s = st; if (idx == 0) s->asym = v != 0; else s->tight = v != 0; }

static const ep_param_desc_t ad_params[] = {
    { "Asym Clip", EP_PARAM_TOGGLE, 0, 1, 1, NULL, 0 },
    { "Tight",     EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.asym_drive",
    .name = "Asym Drive",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Drive",
    .pot_names = { "Drive", "Tone", "Level" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_HZ, EP_POT_FMT_PERCENT },
    .fs_left_label = "Asym/Sym",
    .fs_right_label = "Tight",
    .params = ad_params,
    .param_count = 2,
    .init = ad_init,
    .deinit = ad_deinit,
    .process_block = ad_process,
    .on_footswitch = ad_fs,
    .update_leds = ad_leds,
    .get_status_text = ad_status,
    .format_pot = ad_fmt_pot,
    .get_param = ad_get_param,
    .set_param = ad_set_param,
};
