/**
 * @file fx_phase_shifter.c
 * @brief Phase Shifter: 4/8/12-stage all-pass cascade + RISE + STEP modes.
 *
 *   Pot 0: Rate  (0.1 .. 8.0 Hz)
 *   Pot 1: Depth (sweep width)
 *   Pot 2: Res   (resonance feedback 0 .. 82%)
 *   FS Left:  Stage (4-STG -> 8-STG -> 12-STG -> RISE -> STEP)
 *   FS Right: Hold  (freezes current phaser notch)
 *
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const ep_host_t *host;
    float ap_z[12];
    float fb_y;
    float lfo;
    int mode; /* 0=4STG, 1=8STG, 2=12STG, 3=RISE, 4=STEP */
    bool hold;
    float peak;
} ph_t;

static void *ph_init(const ep_host_t *h)
{
    ph_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->mode = 1; /* 8-stage default */
    return s;
}

static void ph_deinit(void *st) { ph_t *s = st; if (s) s->host->release(s); }

static void ph_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    ph_t *s = st;
    float rate = 0.1f + 7.9f * pots[0] * pots[0];
    float depth = pots[1];
    float res = 0.80f * pots[2];
    float dph = rate / (float)EP_SAMPLE_RATE;
    int stages = (s->mode == 0) ? 4 : ((s->mode == 2) ? 12 : 8);

    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        if (!s->hold) {
            s->lfo += dph;
            if (s->lfo >= 1.0f) s->lfo -= 1.0f;
        }
        float mod;
        if (s->mode == 3) { /* RISE sawtooth sweep */
            mod = s->lfo;
        } else if (s->mode == 4) { /* STEP 8-level quantized S&H */
            mod = floorf(s->lfo * 8.0f) / 7.0f;
        } else {
            mod = 0.5f + 0.5f * sinf((float)(2.0 * EP_PI) * s->lfo);
        }

        float fc = 220.0f * powf(3600.0f / 220.0f, 0.15f + 0.85f * depth * mod);
        float w = tanf((float)EP_PI * fc / (float)EP_SAMPLE_RATE);
        float a = (w - 1.0f) / (w + 1.0f);

        float x = in[i];
        float v = x + s->fb_y * res;
        for (int k = 0; k < stages; k++) {
            float yk = a * v + s->ap_z[k];
            s->ap_z[k] = v - a * yk;
            v = yk;
        }
        s->fb_y = tanhf(v);
        float y = 0.55f * x + 0.55f * v;
        out[i] = tanhf(y);
        float ab = fabsf(out[i]);
        if (ab > pk) pk = ab;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void ph_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    ph_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->mode = (s->mode + 1) % 5;
    else if (fs == EP_FS_RIGHT) s->hold = !s->hold;
}

static void ph_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    ph_t *s = st;
    float p = 0.5f + 0.5f * sinf((float)(2.0 * EP_PI) * s->lfo);
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float d = fabsf((float)i / 7.0f - p);
        uint8_t g = (uint8_t)(fmaxf(0.0f, 1.0f - d * 3.0f) * 255.0f);
        leds[i] = (ep_led_rgb_t){ (uint8_t)(g / 3), g, 12 };
    }
}

static void ph_status(void *st, ep_status_t *o)
{
    ph_t *s = st;
    static const char *const m[5] = { "4-STG", "8-STG", "12-STG", "RISE", "STEP" };
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Stage %s | %s", m[s->mode], s->hold ? "HOLD" : "SWEEP");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void ph_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.2f Hz", 0.1f + 7.9f * v * v);
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t ph_get_param(void *st, int idx) { ph_t *s = st; return idx == 0 ? s->mode : (s->hold ? 1 : 0); }
static void ph_set_param(void *st, int idx, int32_t v)
{
    ph_t *s = st;
    if (idx == 0) s->mode = (v % 5 + 5) % 5;
    else s->hold = v != 0;
}

static const char *const ph_modes[] = { "4-Stage", "8-Stage", "12-Stage", "Rise", "Step" };
static const ep_param_desc_t ph_params[] = {
    { "Stage", EP_PARAM_ENUM,   0, 4, 1, ph_modes, 5 },
    { "Hold",  EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.phase_shifter",
    .name = "Phase Shifter",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Modulation",
    .pot_names = { "Rate", "Depth", "Res" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT, EP_POT_FMT_PERCENT },
    .fs_left_label = "Stage",
    .fs_right_label = "Hold",
    .params = ph_params,
    .param_count = 2,
    .init = ph_init,
    .deinit = ph_deinit,
    .process_block = ph_process,
    .on_footswitch = ph_fs,
    .update_leds = ph_leds,
    .get_status_text = ph_status,
    .format_pot = ph_fmt_pot,
    .get_param = ph_get_param,
    .set_param = ph_set_param,
};
