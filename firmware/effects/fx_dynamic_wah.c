/**
 * @file fx_dynamic_wah.c
 * @brief Auto Wah: envelope-controlled resonant auto-wah (UP / DOWN)
 *        plus Humanizer dual-formant vowel filter (A <-> O / E).
 *
 *   Pot 0: Sens   (envelope trigger sensitivity)
 *   Pot 1: Manual (base cutoff frequency 250 .. 1800 Hz)
 *   Pot 2: Decay  (envelope release speed + resonance)
 *   FS Left:  Mode  (UP -> DOWN -> HUMAN)
 *   FS Right: Tempo (Envelope vs Rhythmic Auto-Sweep)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const ep_host_t *host;
    float env;
    float svf_lp, svf_bp;
    float v1_lp, v1_bp, v2_lp, v2_bp;
    float lfo;
    int mode; /* 0=UP, 1=DOWN, 2=HUMAN */
    bool tempo_mode;
    float peak;
} aw_t;

static void *aw_init(const ep_host_t *h)
{
    aw_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    return s;
}

static void aw_deinit(void *st) { aw_t *s = st; if (s) s->host->release(s); }

static void aw_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    aw_t *s = st;
    float sens = 1.5f + 12.0f * pots[0] * pots[0];
    float manual = pots[1];
    float decay_sec = 0.04f + 0.45f * pots[2];
    float rel = expf(-1.0f / (decay_sec * (float)EP_SAMPLE_RATE));
    float att = expf(-1.0f / (0.004f * (float)EP_SAMPLE_RATE));
    float q_inv = 0.18f + 0.16f * (1.0f - pots[2]); /* resonant wah peak */
    float dlfo = (1.2f + 4.5f * pots[0]) / (float)EP_SAMPLE_RATE;

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        float ax = fabsf(x);
        if (ax > s->env) s->env = att * s->env + (1.0f - att) * ax;
        else             s->env = rel * s->env + (1.0f - rel) * ax;

        s->lfo += dlfo; if (s->lfo >= 1.0f) s->lfo -= 1.0f;
        float ctrl = s->tempo_mode
            ? (0.5f + 0.5f * sinf((float)(2.0 * EP_PI) * s->lfo))
            : fminf(1.0f, s->env * sens);

        float y;
        if (s->mode == 2) {
            /* Humanizer: morph between vowel 'U/O' (380/820 Hz) and 'A/E' (760/2150 Hz) */
            float m = fminf(1.0f, fmaxf(0.0f, ctrl * 0.85f + manual * 0.35f));
            float f1 = 360.0f + m * 420.0f;
            float f2 = 820.0f + m * 1380.0f;
            float g1 = 2.0f * sinf((float)EP_PI * f1 / (float)EP_SAMPLE_RATE);
            float g2 = 2.0f * sinf((float)EP_PI * f2 / (float)EP_SAMPLE_RATE);
            float hp1 = x - s->v1_lp - 0.18f * s->v1_bp;
            s->v1_bp += g1 * hp1; s->v1_lp += g1 * s->v1_bp;
            float hp2 = x - s->v2_lp - 0.20f * s->v2_bp;
            s->v2_bp += g2 * hp2; s->v2_lp += g2 * s->v2_bp;
            y = 0.22f * x + 0.62f * s->v1_bp + 0.52f * s->v2_bp;
        } else {
            float sweep = (s->mode == 0) ? ctrl : (1.0f - ctrl);
            float fc = 260.0f * powf(3400.0f / 260.0f, fminf(1.0f, manual * 0.45f + sweep * 0.72f));
            float f = 2.0f * sinf((float)EP_PI * fc / (float)EP_SAMPLE_RATE);
            if (f > 0.65f) f = 0.65f;
            float hp = x - s->svf_lp - q_inv * s->svf_bp;
            s->svf_bp += f * hp;
            s->svf_lp += f * s->svf_bp;
            y = 0.25f * x + 0.90f * s->svf_bp;
        }
        out[i] = tanhf(y * 1.15f);
        float ab = fabsf(out[i]);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void aw_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    aw_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->mode = (s->mode + 1) % 3;
    else if (fs == EP_FS_RIGHT) s->tempo_mode = !s->tempo_mode;
}

static void aw_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    aw_t *s = st;
    int pos = (int)fminf(7.0f, s->env * 22.0f);
    for (int i = 0; i < EP_NUM_LEDS; i++)
        leds[i] = (i <= pos) ? (ep_led_rgb_t){ 245, 195, 75 } : (ep_led_rgb_t){ 22, 16, 6 };
}

static void aw_status(void *st, ep_status_t *o)
{
    aw_t *s = st;
    static const char *const m[3] = { "UP", "DOWN", "HUMAN" };
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Mode %s | %s", m[s->mode], s->tempo_mode ? "TEMPO" : "ENV");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void aw_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 1) snprintf(buf, len, "%.0f Hz", 260.0f * powf(1800.0f / 260.0f, v));
    else if (pot == 2) snprintf(buf, len, "%.0f ms", 40.0f + 450.0f * v);
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t aw_get_param(void *st, int idx) { aw_t *s = st; return idx == 0 ? s->mode : (s->tempo_mode ? 1 : 0); }
static void aw_set_param(void *st, int idx, int32_t v)
{
    aw_t *s = st;
    if (idx == 0) s->mode = (v % 3 + 3) % 3;
    else s->tempo_mode = v != 0;
}

static const char *const aw_modes[] = { "Up", "Down", "Humanizer" };
static const ep_param_desc_t aw_params[] = {
    { "Mode",  EP_PARAM_ENUM,   0, 2, 0, aw_modes, 3 },
    { "Tempo", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.dynamic_wah",
    .name = "Auto Wah",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Filter",
    .pot_names = { "Sens", "Manual", "Decay" },
    .pot_fmt = { EP_POT_FMT_PERCENT, EP_POT_FMT_HZ, EP_POT_FMT_CUSTOM },
    .fs_left_label = "Mode",
    .fs_right_label = "Tempo",
    .params = aw_params,
    .param_count = 2,
    .init = aw_init,
    .deinit = aw_deinit,
    .process_block = aw_process,
    .on_footswitch = aw_fs,
    .update_leds = aw_leds,
    .get_status_text = aw_status,
    .format_pot = aw_fmt_pot,
    .get_param = aw_get_param,
    .set_param = aw_set_param,
};
