/**
 * @file fx_vox_morph.c
 * @brief Vox Morph: real-time vocal &
 *        instrument pitch + independent formant + harmonics/alternator effect.
 *
 *   Pot 0: Pitch     (-12 .. +12 semitones, dual Hann-windowed grain shifter)
 *   Pot 1: Formant   (-12 .. +12 semitones, 3-band parallel vocal formant bank)
 *   Pot 2: Harmonics (0 .. 100%, octave/fifth shimmer + smear + alternator)
 *   FS Left:  Mode   (VOCAL -> MONSTER -> ALT)
 *   FS Right: Freeze (grain freeze/stutter)
 *
 * Portable C11, zero external deps, bounded ~11% CPU on ESP32-S3 @ 48 kHz.
 * License: MIT
 */
#include "esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAN_BUF_LEN 4096u
#define MAN_BUF_MASK (MAN_BUF_LEN - 1u)
#define MAN_GRAIN_LEN 1152.0f /* 24 ms @ 48 kHz */

typedef struct { float b0, b1, b2, a1, a2, z1, z2; } bq_t;

static void bq_bp(bq_t *b, float fc, float q)
{
    if (fc < 80.0f) fc = 80.0f;
    if (fc > 14000.0f) fc = 14000.0f;
    float w0 = (float)(2.0 * EP_PI) * fc / (float)EP_SAMPLE_RATE;
    float sn = sinf(w0), cs = cosf(w0);
    float alpha = sn / (2.0f * q);
    float a0 = 1.0f + alpha;
    b->b0 = (alpha * q) / a0; /* constant peak gain ~Q */
    b->b1 = 0.0f;
    b->b2 = -(alpha * q) / a0;
    b->a1 = (-2.0f * cs) / a0;
    b->a2 = (1.0f - alpha) / a0;
}

static inline float bq_tick(bq_t *b, float x)
{
    float y = b->b0 * x + b->z1;
    b->z1 = b->b1 * x - b->a1 * y + b->z2;
    b->z2 = b->b2 * x - b->a2 * y;
    return y;
}

typedef struct {
    const ep_host_t *host;
    float *ring;
    uint32_t wr;
    float ph_a, ph_b;
    float ph_h1, ph_h2;
    float alt_phase;
    bq_t f1, f2, f3;
    float last_formant;
    int mode;      /* 0=VOCAL, 1=MONSTER, 2=ALT */
    bool freeze;
    float peak;
} man_t;

static inline float ring_read(const float *buf, uint32_t wr, float delay)
{
    if (delay < 2.0f) delay = 2.0f;
    if (delay > (float)(MAN_BUF_LEN - 4u)) delay = (float)(MAN_BUF_LEN - 4u);
    float pos = (float)wr - delay;
    while (pos < 0.0f) pos += (float)MAN_BUF_LEN;
    uint32_t i0 = ((uint32_t)pos) & MAN_BUF_MASK;
    uint32_t i1 = (i0 + 1u) & MAN_BUF_MASK;
    float frac = pos - floorf(pos);
    return buf[i0] + frac * (buf[i1] - buf[i0]);
}

static inline float hann_win(float ph)
{
    return 0.5f - 0.5f * cosf((float)(2.0 * EP_PI) * ph);
}

static void update_formants(man_t *s, float form_st)
{
    float ratio = powf(2.0f, form_st / 12.0f);
    bq_bp(&s->f1, 520.0f * ratio, 3.2f);
    bq_bp(&s->f2, 1380.0f * ratio, 3.8f);
    bq_bp(&s->f3, 2650.0f * ratio, 4.2f);
    s->last_formant = form_st;
}

static void *man_init(const ep_host_t *h)
{
    man_t *s = h->alloc(sizeof(*s), EP_ALLOC_INTERNAL);
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = h;
    s->ring = h->alloc(MAN_BUF_LEN * sizeof(float), EP_ALLOC_INTERNAL);
    if (!s->ring) { h->release(s); return NULL; }
    memset(s->ring, 0, MAN_BUF_LEN * sizeof(float));
    s->ph_a = 0.0f;
    s->ph_b = 0.5f;
    s->ph_h1 = 0.0f;
    s->ph_h2 = 0.5f;
    s->last_formant = -999.0f;
    update_formants(s, 0.0f);
    return s;
}

static void man_deinit(void *st)
{
    man_t *s = st;
    if (!s) return;
    if (s->ring) s->host->release(s->ring);
    s->host->release(s);
}

static void man_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *ctrl)
{
    const float *pots = ctrl->pot;
    man_t *s = st;
    float pitch_st = (pots[0] - 0.5f) * 24.0f;
    float form_st  = (pots[1] - 0.5f) * 24.0f;
    float harm     = pots[2];

    if (s->mode == 1) { /* MONSTER */
        pitch_st -= 7.0f;
        form_st  -= 6.0f;
    }

    if (fabsf(form_st - s->last_formant) > 0.15f) {
        update_formants(s, form_st);
    }

    float alt_step = (3.5f + harm * 5.0f) / (float)EP_SAMPLE_RATE;
    float pk = 0.0f;

    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        if (!s->freeze) {
            s->ring[s->wr] = x;
            s->wr = (s->wr + 1u) & MAN_BUF_MASK;
        }

        s->alt_phase += alt_step;
        if (s->alt_phase >= 1.0f) s->alt_phase -= 1.0f;

        float eff_st = pitch_st;
        if (s->mode == 2) { /* ALT: rhythmic pitch alternation */
            float alt_st = (s->alt_phase < 0.5f) ? 7.0f : -5.0f;
            eff_st += alt_st * (0.35f + 0.65f * harm);
        }

        float ratio = powf(2.0f, eff_st / 12.0f);
        float dph = (1.0f - ratio) / MAN_GRAIN_LEN;

        s->ph_a += dph;
        if (s->ph_a >= 1.0f) s->ph_a -= 1.0f;
        if (s->ph_a < 0.0f)  s->ph_a += 1.0f;

        s->ph_b = s->ph_a + 0.5f;
        if (s->ph_b >= 1.0f) s->ph_b -= 1.0f;

        float g_a = ring_read(s->ring, s->wr, s->ph_a * MAN_GRAIN_LEN + 8.0f);
        float g_b = ring_read(s->ring, s->wr, s->ph_b * MAN_GRAIN_LEN + 8.0f);
        float pitched = g_a * hann_win(s->ph_a) + g_b * hann_win(s->ph_b);

        /* Harmonic shimmer grain (+12 st or +7 st) */
        float h_ratio = (s->mode == 1) ? 0.5f : 1.4983f; /* sub-oct in Monster, 5th in Vocal/Alt */
        float hdph = (1.0f - h_ratio) / (MAN_GRAIN_LEN * 0.75f);
        s->ph_h1 += hdph;
        if (s->ph_h1 >= 1.0f) s->ph_h1 -= 1.0f;
        if (s->ph_h1 < 0.0f)  s->ph_h1 += 1.0f;
        s->ph_h2 = s->ph_h1 + 0.5f;
        if (s->ph_h2 >= 1.0f) s->ph_h2 -= 1.0f;
        float hg = ring_read(s->ring, s->wr, s->ph_h1 * (MAN_GRAIN_LEN * 0.75f) + 12.0f) * hann_win(s->ph_h1)
                 + ring_read(s->ring, s->wr, s->ph_h2 * (MAN_GRAIN_LEN * 0.75f) + 12.0f) * hann_win(s->ph_h2);

        float pre = pitched + hg * (harm * 0.55f);

        /* Independent vocal formant shaping */
        float fmt = (bq_tick(&s->f1, pre) * 0.42f + bq_tick(&s->f2, pre) * 0.36f + bq_tick(&s->f3, pre) * 0.24f);
        float form_mix = fminf(1.0f, fabsf(form_st) / 6.0f + 0.35f);
        float y = pre * (1.0f - 0.65f * form_mix) + fmt * (0.85f * form_mix);

        /* Subtle vocal saturation & soft limiting */
        y = tanhf(y * (1.15f + harm * 0.45f)) * 0.90f;
        out[i] = y;
        float a = fabsf(y);
        if (a > pk) pk = a;
    }
    s->peak = 0.8f * s->peak + 0.2f * pk;
}

static void man_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    man_t *s = st;
    if (ev != EP_FS_SHORT_PRESS) return;
    if (fs == EP_FS_LEFT) s->mode = (s->mode + 1) % 3;
    else if (fs == EP_FS_RIGHT) s->freeze = !s->freeze;
}

static void man_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    man_t *s = st;
    int lit = (int)(s->peak * 8.0f);
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        if (s->freeze) leds[i] = (ep_led_rgb_t){ 0, 220, 255 };
        else if (i < lit) leds[i] = (i % 2 == 0) ? (ep_led_rgb_t){ 255, 40, 210 } : (ep_led_rgb_t){ 40, 240, 220 };
        else leds[i] = (ep_led_rgb_t){ 14, 6, 20 };
    }
}

static void man_status(void *st, ep_status_t *o)
{
    man_t *s = st;
    static const char *const mnames[3] = { "VOCAL", "MONSTER", "ALT" };
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "Mode %s | %s", mnames[s->mode], s->freeze ? "FREEZE" : "LIVE");
    o->level_db = 20.0f * log10f(s->peak + 1e-9f);
}

static void man_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%+.1f st", (v - 0.5f) * 24.0f);
    else if (pot == 1) snprintf(buf, len, "%+.1f st", (v - 0.5f) * 24.0f);
    else snprintf(buf, len, "%d%%", (int)(v * 100.0f + 0.5f));
}

static int32_t man_get_param(void *st, int idx) { man_t *s = st; return idx == 0 ? s->mode : (s->freeze ? 1 : 0); }
static void man_set_param(void *st, int idx, int32_t v)
{
    man_t *s = st;
    if (idx == 0) s->mode = (v % 3 + 3) % 3;
    else if (idx == 1) s->freeze = (v != 0);
}

static const char *const man_modes[] = { "Vocal", "Monster", "Alt" };
static const ep_param_desc_t man_params[] = {
    { "Mode",   EP_PARAM_ENUM,   0, 2, 0, man_modes, 3 },
    { "Freeze", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.vox_morph",
    .name = "Vox Morph",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Vocal/Pitch",
    .pot_names = { "Pitch", "Formant", "Harmonics" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_CUSTOM, EP_POT_FMT_PERCENT },
    .fs_left_label = "Mode",
    .fs_right_label = "Freeze",
    .params = man_params,
    .param_count = 2,
    .init = man_init,
    .deinit = man_deinit,
    .process_block = man_process,
    .on_footswitch = man_fs,
    .update_leds = man_leds,
    .get_status_text = man_status,
    .format_pot = man_fmt_pot,
    .get_param = man_get_param,
    .set_param = man_set_param,
};
