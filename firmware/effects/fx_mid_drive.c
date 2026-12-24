/**
 * @file fx_mid_drive.c
 * @brief Mid Drive: mid-hump symmetrical-clipping overdrive circuit model:
 *        iconic 720 Hz op-amp feedback mid-hump + symmetric anti-parallel silicon
 *        diode soft clipping blended with unclipped clean lows + passive RC tone.
 *
 *   Pot 0: Drive  (Overdrive feedback gain)
 *   Pot 1: Tone   (720 Hz .. 3.5 kHz warm mid-focused tone)
 *   Pot 2: Level  (output volume)
 *   FS Left:  Warm/Bright (Vintage warm voicing vs brighter voicing)
 *   FS Right: Fat       (lowers 720 Hz corner to 380 Hz for fuller lows)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const ep_host_t *host;
    float hp720_x1, hp720_y1;
    float lp_y1;
    float hump_z1, hump_z2;
    bool bright_mode;
    bool fat_mod;
    float peak;
} md_t;

static void *md_init(const ep_host_t *h)
{
    md_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    return s;
}

static void md_deinit(void *st) { md_t *s = st; if (s) s->host->release(s); }

static void md_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    md_t *s = st;
    float dt = 1.0f / (float)EP_SAMPLE_RATE;
    float drive = 1.5f + 30.0f * pots[0] * pots[0];
    float fc_hp = s->fat_mod ? 380.0f : 720.0f;
    float rc_hp = 1.0f / ((float)(2.0 * EP_PI) * fc_hp);
    float a_hp = rc_hp / (rc_hp + dt);

    float fc_hi = s->bright_mode ? 4100.0f : 3200.0f;
    float fc_tone = 680.0f * powf(fc_hi / 680.0f, pots[1]);
    float a_lp = 1.0f - expf(-(float)(2.0 * EP_PI) * fc_tone * dt);
    float lvl = pots[2] * 1.40f;

    /* Iconic 720 Hz mid-hump peaking filter */
    float w0 = (float)(2.0 * EP_PI) * 720.0f * dt;
    float cs = cosf(w0), sn = sinf(w0);
    float alpha = sn / (2.0f * 0.9f);
    float A = 1.38f;
    float b0 = (1.0f + alpha * A) / (1.0f + alpha / A);
    float b1 = (-2.0f * cs) / (1.0f + alpha / A);
    float b2 = (1.0f - alpha * A) / (1.0f + alpha / A);
    float a1 = (-2.0f * cs) / (1.0f + alpha / A);
    float a2 = (1.0f - alpha / A) / (1.0f + alpha / A);

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        float hp = a_hp * (s->hp720_y1 + x - s->hp720_x1);
        s->hp720_x1 = x; s->hp720_y1 = hp;

        /* Symmetric soft diode clipping in op-amp feedback loop + clean signal passthrough */
        float clipped = tanhf(hp * drive) * 0.60f + x * 0.28f;

        /* Mid-hump shaping */
        float m = b0 * clipped + s->hump_z1;
        s->hump_z1 = b1 * clipped - a1 * m + s->hump_z2;
        s->hump_z2 = b2 * clipped - a2 * m;

        /* Passive RC Tone lowpass */
        s->lp_y1 += a_lp * (m - s->lp_y1);
        float y = tanhf(s->lp_y1 * lvl);
        out[i] = y;
        float ab = fabsf(y);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void md_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    md_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->bright_mode = !s->bright_mode;
    else if (fs == EP_FS_RIGHT) s->fat_mod = !s->fat_mod;
}

static void md_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    md_t *s = st;
    int lit = (int)(s->peak * 8.0f);
    for (int i = 0; i < EP_NUM_LEDS; i++)
        leds[i] = (i < lit) ? (ep_led_rgb_t){ 40, 240, 85 } : (ep_led_rgb_t){ 4, 22, 8 };
}

static void md_status(void *st, ep_status_t *o)
{
    md_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Model %s | Fat %s", s->bright_mode ? "BRIGHT" : "WARM", s->fat_mod ? "ON" : "OFF");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void md_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.1fx", 1.5f + 30.0f * v * v);
    else if (pot == 1) snprintf(buf, len, "%.0f Hz", 680.0f * powf(3500.0f / 680.0f, v));
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t md_get_param(void *st, int idx) { md_t *s = st; return idx == 0 ? (s->bright_mode ? 1 : 0) : (s->fat_mod ? 1 : 0); }
static void md_set_param(void *st, int idx, int32_t v) { md_t *s = st; if (idx == 0) s->bright_mode = v != 0; else s->fat_mod = v != 0; }

static const ep_param_desc_t md_params[] = {
    { "Bright Mode", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
    { "Fat Mod",  EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.mid_drive",
    .name = "Mid Drive",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Drive",
    .pot_names = { "Drive", "Tone", "Level" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_HZ, EP_POT_FMT_PERCENT },
    .fs_left_label = "Warm/Bright",
    .fs_right_label = "Fat",
    .params = md_params,
    .param_count = 2,
    .init = md_init,
    .deinit = md_deinit,
    .process_block = md_process,
    .on_footswitch = md_fs,
    .update_leds = md_leds,
    .get_status_text = md_status,
    .format_pot = md_fmt_pot,
    .get_param = md_get_param,
    .set_param = md_set_param,
};
