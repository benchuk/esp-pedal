/**
 * @file fx_example.c
 * @brief Minimal real-time-safe C11 effect template for esp-pedal.
 *
 * Replace "example" / "ex_" with your effect slug and implement the DSP inside
 * ex_process(). Export symbol MUST stay `ep_effect_descriptor` (CMake renames
 * it via -Dep_effect_descriptor=ep_fx_<slug> for static linking).
 *
 * License: MIT
 */
#include "../sdk/esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const ep_host_t *host;
    /* Smoothed knob state (0..1) */
    float p0_s, p1_s, p2_s;
    /* Optional secondary toggle */
    bool  alt_mode;
    /* Simple peak meter for legacy 8-LED hook */
    float peak_out;
} ex_t;

static void *ex_init(const ep_host_t *host)
{
    ex_t *s = (ex_t *)ep_alloc_internal(host, sizeof(ex_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    s->p0_s = -1.0f; /* snap smoothed controls on first block */
    return s;
}

static void ex_deinit(void *st)
{
    ex_t *s = (ex_t *)st;
    if (s) s->host->release(s);
}

static void ex_process(void *st, const float *in, float *out, uint32_t n,
                       const ep_controls_t *c)
{
    ex_t *s = (ex_t *)st;
    const float p0_t = c->pot[0];
    const float p1_t = c->pot[1];
    const float p2_t = c->pot[2];

    if (s->p0_s < 0.0f) {
        s->p0_s = p0_t;
        s->p1_s = p1_t;
        s->p2_s = p2_t;
    }

    const float smooth = 0.02f; /* ~1 ms at 48 kHz */
    float pk = 0.0f;

    for (uint32_t i = 0; i < n; i++) {
        s->p0_s += smooth * (p0_t - s->p0_s);
        s->p1_s += smooth * (p1_t - s->p1_s);
        s->p2_s += smooth * (p2_t - s->p2_s);

        float x = in[i];

        /* --- Replace with your real-time DSP --- */
        float wet = x;
        float mix = s->p2_s;
        float y = x * (1.0f - mix) + wet * mix;
        /* --------------------------------------- */

        if (y > 1.0f) y = 1.0f;
        else if (y < -1.0f) y = -1.0f;

        out[i] = y;
        float ay = fabsf(y);
        if (ay > pk) pk = ay;
    }

    s->peak_out = (pk > s->peak_out) ? pk : s->peak_out * 0.995f;
}

static void ex_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    ex_t *s = (ex_t *)st;
    if (fs == EP_FS_LEFT && ev == EP_FS_SHORT_PRESS) {
        s->alt_mode = !s->alt_mode;
    }
}

static void ex_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    ex_t *s = (ex_t *)st;
    uint8_t v = (uint8_t)(fminf(1.0f, s->peak_out) * 255.0f);
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        leds[i] = (ep_led_rgb_t){ 0, v, (uint8_t)(v / 2) };
    }
}

static void ex_status(void *st, ep_status_t *o)
{
    ex_t *s = (ex_t *)st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Mode: %s", s->alt_mode ? "ALT" : "STD");
    o->level_db = 20.0f * log10f(s->peak_out + 1e-9f);
}

static void ex_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    (void)pot;
    snprintf(buf, len, "%.0f%%", v * 100.0f);
}

static int32_t ex_get_param(void *st, int idx)
{
    ex_t *s = (ex_t *)st;
    return (idx == 0) ? (int32_t)s->alt_mode : 0;
}

static void ex_set_param(void *st, int idx, int32_t v)
{
    ex_t *s = (ex_t *)st;
    if (idx == 0) s->alt_mode = (v != 0);
}

static const ep_param_desc_t ex_params[] = {
    { "Alt Mode", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic          = EP_EFFECT_MAGIC,
    .sdk_version    = EP_SDK_VERSION,
    .id             = "org.2bitornot2bit.example",
    .name           = "Example FX",
    .author         = "2BitOrNot2Bit",
    .version        = "1.0.0",
    .category       = "Modulation",
    .pot_names      = { "Param 1", "Param 2", "Mix" },
    .pot_fmt        = { EP_POT_FMT_PERCENT, EP_POT_FMT_PERCENT, EP_POT_FMT_PERCENT },
    .fs_left_label  = "Mode",
    .fs_right_label = "Bypass",
    .params         = ex_params,
    .param_count    = 1,
    .init           = ex_init,
    .deinit         = ex_deinit,
    .process_block  = ex_process,
    .on_footswitch  = ex_fs,
    .update_leds    = ex_leds,
    .get_status_text = ex_status,
    .format_pot     = ex_fmt_pot,
    .get_param      = ex_get_param,
    .set_param      = ex_set_param,
};
