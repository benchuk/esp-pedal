/**
 * @file fx_poly_overtone.c
 * @brief Poly Overtone harmonic overtone generator:
 *        combines clean guitar with dual-grain octave-up/sub-octave shimmer,
 *        full-wave overtone harmonics, detuned organ chorus, and tone filter.
 *
 *   Pot 0: Detune  (harmonic spread / organ detune)
 *   Pot 1: Tone    (800 Hz .. 7.5 kHz harmonic brightness)
 *   Pot 2: Balance (dry / overtone balance)
 *   FS Left:  Mode (1:UNISON -> 2:OCT UP -> 3:SUB+OCT)
 *   FS Right: Hold (freeze overtone shimmer tail)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define PO_BUF_LEN 4096u
#define PO_BUF_MASK (PO_BUF_LEN - 1u)
#define PO_GRAIN 1024.0f

typedef struct {
    const ep_host_t *host;
    float *ring;
    uint32_t wr;
    float ph_up, ph_sub, lfo;
    float lp_y1, dc_x1, dc_y1;
    int mode; /* 0=UNISON, 1=OCT UP, 2=SUB+OCT */
    bool hold;
    float peak;
} po_t;

static inline float po_read(const float *buf, uint32_t wr, float d)
{
    if (d < 2.0f) d = 2.0f;
    if (d > (float)(PO_BUF_LEN - 4u)) d = (float)(PO_BUF_LEN - 4u);
    float pos = (float)wr - d;
    while (pos < 0.0f) pos += (float)PO_BUF_LEN;
    uint32_t i0 = ((uint32_t)pos) & PO_BUF_MASK;
    uint32_t i1 = (i0 + 1u) & PO_BUF_MASK;
    float f = pos - floorf(pos);
    return buf[i0] + f * (buf[i1] - buf[i0]);
}

static inline float po_hann(float p) { return 0.5f - 0.5f * cosf((float)(2.0 * EP_PI) * p); }

static void *po_init(const ep_host_t *h)
{
    po_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->ring = h->alloc(PO_BUF_LEN * sizeof(float), EP_ALLOC_INTERNAL);
    if (!s->ring) { h->release(s); return NULL; }
    memset(s->ring, 0, PO_BUF_LEN * sizeof(float));
    s->mode = 1; /* default OCT UP shimmer */
    return s;
}

static void po_deinit(void *st)
{
    po_t *s = st;
    if (!s) return;
    if (s->ring) s->host->release(s->ring);
    s->host->release(s);
}

static void po_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    po_t *s = st;
    float detune = pots[0];
    float fc_tone = 800.0f * powf(7500.0f / 800.0f, pots[1]);
    float a_lp = 1.0f - expf(-(float)(2.0 * EP_PI) * fc_tone / (float)EP_SAMPLE_RATE);
    float bal = pots[2];

    float up_ratio = (s->mode == 0) ? (1.0f + 0.012f * detune) : (2.0f + 0.015f * detune);
    float sub_ratio = 0.5f - 0.006f * detune;
    float dph_up  = (1.0f - up_ratio) / PO_GRAIN;
    float dph_sub = (1.0f - sub_ratio) / (PO_GRAIN * 1.4f);
    float dlfo = (0.6f + 2.8f * detune) / (float)EP_SAMPLE_RATE;

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        if (!s->hold) {
            s->ring[s->wr] = x;
            s->wr = (s->wr + 1u) & PO_BUF_MASK;
        }
        s->lfo += dlfo; if (s->lfo >= 1.0f) s->lfo -= 1.0f;

        s->ph_up += dph_up;
        if (s->ph_up >= 1.0f) s->ph_up -= 1.0f;
        if (s->ph_up < 0.0f)  s->ph_up += 1.0f;
        float ph_up2 = s->ph_up + 0.5f; if (ph_up2 >= 1.0f) ph_up2 -= 1.0f;
        float oct_up = po_read(s->ring, s->wr, s->ph_up * PO_GRAIN + 8.0f) * po_hann(s->ph_up)
                     + po_read(s->ring, s->wr, ph_up2 * PO_GRAIN + 8.0f) * po_hann(ph_up2);

        s->ph_sub += dph_sub;
        if (s->ph_sub >= 1.0f) s->ph_sub -= 1.0f;
        if (s->ph_sub < 0.0f)  s->ph_sub += 1.0f;
        float ph_sub2 = s->ph_sub + 0.5f; if (ph_sub2 >= 1.0f) ph_sub2 -= 1.0f;
        float oct_sub = po_read(s->ring, s->wr, s->ph_sub * (PO_GRAIN * 1.4f) + 12.0f) * po_hann(s->ph_sub)
                      + po_read(s->ring, s->wr, ph_sub2 * (PO_GRAIN * 1.4f) + 12.0f) * po_hann(ph_sub2);

        /* Detuned organ chorus tap */
        float dtap = (9.0f + (1.5f + 3.5f * detune) * sinf((float)(2.0 * EP_PI) * s->lfo)) * 48.0f;
        float ch = po_read(s->ring, s->wr, dtap);

        /* Gentle full-wave harmonic sparkle (DC-blocked) */
        float fw = fabsf(x) * 0.35f;
        float dc = fw - s->dc_x1 + 0.995f * s->dc_y1;
        s->dc_x1 = fw; s->dc_y1 = dc;

        float wet = 0.0f;
        if (s->mode == 0) wet = 0.55f * oct_up + 0.45f * ch + 0.25f * dc;
        else if (s->mode == 1) wet = 0.65f * oct_up + 0.30f * ch + 0.25f * dc;
        else wet = 0.50f * oct_up + 0.55f * oct_sub + 0.25f * ch;

        s->lp_y1 += a_lp * (wet - s->lp_y1);
        float y = x * (1.0f - 0.55f * bal) + s->lp_y1 * (0.95f * bal);
        out[i] = tanhf(y);
        float ab = fabsf(out[i]);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void po_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    po_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->mode = (s->mode + 1) % 3;
    else if (fs == EP_FS_RIGHT) s->hold = !s->hold;
}

static void po_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    po_t *s = st;
    int lit = (int)(s->peak * 8.0f);
    for (int i = 0; i < EP_NUM_LEDS; i++)
        leds[i] = (i < lit) ? (ep_led_rgb_t){ 70, 175, 255 } : (ep_led_rgb_t){ 8, 16, 28 };
}

static void po_status(void *st, ep_status_t *o)
{
    po_t *s = st;
    static const char *const m[3] = { "1:UNISON", "2:OCT UP", "3:SUB+OCT" };
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Mode %s | %s", m[s->mode], s->hold ? "HOLD" : "LIVE");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void po_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 1) snprintf(buf, len, "%.0f Hz", 800.0f * powf(7500.0f / 800.0f, v));
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t po_get_param(void *st, int idx) { po_t *s = st; return idx == 0 ? s->mode : (s->hold ? 1 : 0); }
static void po_set_param(void *st, int idx, int32_t v)
{
    po_t *s = st;
    if (idx == 0) s->mode = (v % 3 + 3) % 3;
    else s->hold = v != 0;
}

static const char *const po_modes[] = { "Unison", "Oct Up", "Sub+Oct" };
static const ep_param_desc_t po_params[] = {
    { "Mode", EP_PARAM_ENUM,   0, 2, 1, po_modes, 3 },
    { "Hold", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.poly_overtone",
    .name = "Poly Overtone",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Detune", "Tone", "Balance" },
    .pot_fmt = { EP_POT_FMT_PERCENT, EP_POT_FMT_HZ, EP_POT_FMT_PERCENT },
    .fs_left_label = "Mode",
    .fs_right_label = "Hold",
    .params = po_params,
    .param_count = 2,
    .init = po_init,
    .deinit = po_deinit,
    .process_block = po_process,
    .on_footswitch = po_fs,
    .update_leds = po_leds,
    .get_status_text = po_status,
    .format_pot = po_fmt_pot,
    .get_param = po_get_param,
    .set_param = po_set_param,
};
