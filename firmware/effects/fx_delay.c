/**
 * @file fx_delay.c
 * @brief Clean / tape-style delay up to 2.0 s, delay line in PSRAM.
 *
 * Pots : 1 Time     - 20 ms .. 2000 ms (log), overridden by tap tempo
 *        2 Feedback - 0 .. 0.95 (repeats), 1.0 = infinite
 *        3 Mix      - dry/wet, equal-power
 * FS_RIGHT short : Tap Tempo (moving average of the last 3 intervals)
 * FS_RIGHT long  : clear tap tempo, return to the Time pot
 * FS_LEFT  short : toggle Freeze (infinite hold: feedback = 1, input muted)
 * FS_LEFT  hold  : momentary freeze while held
 * LEDs : beat pulse (flashes on every repeat period), feedback level bar,
 *        LED 8 = freeze indicator (cyan)
 *
 * Tape character: the feedback path has a gentle low-pass (~4.5 kHz) and soft
 * saturation, and delay-time changes are slewed so pitch bends smoothly.
 */
#include "../sdk/esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_DELAY_S   2.0f
#define TAP_MIN_MS    50.0f
#define TAP_MAX_MS    2000.0f
#define TAP_TIMEOUT_MS 2500.0f

typedef struct {
    const ep_host_t *host;
    float   *buf;          /* PSRAM */
    uint32_t len;
    uint32_t wr;
    float    delay_cur;    /* samples, slewed */
    float    delay_tgt;
    float    lp;           /* feedback low-pass state */
    float    lp_a;
    float    fb_s, mix_s;
    bool     freeze;
    bool     hold_freeze;
    /* tap tempo */
    uint64_t sample_clock;
    uint64_t last_tap;
    float    intervals[3];
    int      n_intervals;
    bool     have_tap;
    float    tap_ms;
    /* visuals */
    float    beat_phase;   /* 0..1 within current delay period */
    float    beat_flash;
    float    wet_peak;
} dl_t;

static void *dl_init(const ep_host_t *host)
{
    dl_t *s = (dl_t *)ep_alloc_internal(host, sizeof(dl_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    s->len = (uint32_t)(MAX_DELAY_S * EP_SAMPLE_RATE) + 4;
    s->buf = (float *)ep_alloc_psram(host, s->len * sizeof(float));
    if (!s->buf) { host->release(s); return NULL; }
    memset(s->buf, 0, s->len * sizeof(float));
    s->lp_a = expf(-2.0f * (float)EP_PI * 4500.0f / (float)EP_SAMPLE_RATE);
    s->delay_cur = -1.0f;
    s->fb_s = -1.0f;
    return s;
}

static void dl_deinit(void *st)
{
    dl_t *s = st;
    if (!s) return;
    s->host->release(s->buf);
    s->host->release(s);
}

static inline float read_frac(const dl_t *s, float delay)
{
    float rp = (float)s->wr - delay;
    while (rp < 0.0f) rp += (float)s->len;
    uint32_t i0 = (uint32_t)rp;
    float fr = rp - (float)i0;
    uint32_t i1 = i0 + 1; if (i1 >= s->len) i1 = 0;
    return s->buf[i0] + fr * (s->buf[i1] - s->buf[i0]);
}

static float time_pot_ms(float p) { return 20.0f * powf(2000.0f / 20.0f, p); }

static void dl_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *c)
{
    dl_t *s = st;
    float ms = (s->have_tap) ? s->tap_ms : time_pot_ms(c->pot[0]);
    s->delay_tgt = ms * 0.001f * (float)EP_SAMPLE_RATE;
    if (s->delay_tgt < 1.0f) s->delay_tgt = 1.0f;
    if (s->delay_tgt > (float)(s->len - 3)) s->delay_tgt = (float)(s->len - 3);
    if (s->delay_cur < 0.0f) { s->delay_cur = s->delay_tgt; s->fb_s = c->pot[1]; s->mix_s = c->pot[2]; }

    bool frozen = s->freeze || s->hold_freeze;
    float wet_pk = 0.0f;
    const float slew = 0.0004f;  /* ~50 ms time constant -> tape-style pitch glide */

    for (uint32_t i = 0; i < n; i++) {
        s->fb_s  += 0.01f * (c->pot[1] - s->fb_s);
        s->mix_s += 0.01f * (c->pot[2] - s->mix_s);
        s->delay_cur += slew * (s->delay_tgt - s->delay_cur);

        float d = read_frac(s, s->delay_cur);
        /* tape feedback: low-pass + soft saturation */
        s->lp = (1.0f - s->lp_a) * d + s->lp_a * s->lp;
        float fb = frozen ? 1.0f : 0.95f * s->fb_s;
        float fbs = s->lp * fb;
        fbs = tanhf(fbs * 1.2f) / 1.2f * fb / (fb > 0.0f ? fb : 1.0f); /* gentle sat, keeps loop gain */
        if (frozen) fbs = s->lp; /* unity, no saturation loss while frozen? keep mild */
        if (frozen) fbs = tanhf(s->lp * 1.05f) / 1.05f * 0.999f;

        float x = in[i];
        float w = frozen ? 0.0f : x;
        float wb = w + fbs;
        if (fabsf(wb) < 1e-20f) wb = 0.0f;      /* flush denormals */
        s->buf[s->wr] = wb;
        s->wr = (s->wr + 1) % s->len;

        float mix = s->mix_s;
        float gd = cosf(0.5f * (float)EP_PI * mix);
        float gw = sinf(0.5f * (float)EP_PI * mix);
        float y = gd * x + gw * d;
        if (y > 1.0f) y = 1.0f; else if (y < -1.0f) y = -1.0f;
        out[i] = y;
        float ad = fabsf(d); if (ad > wet_pk) wet_pk = ad;

        /* beat phase */
        s->beat_phase += 1.0f / s->delay_cur;
        if (s->beat_phase >= 1.0f) { s->beat_phase -= 1.0f; s->beat_flash = 1.0f; }
    }
    s->sample_clock += n;
    s->wet_peak = wet_pk > s->wet_peak ? wet_pk : s->wet_peak * 0.99f;

    /* tap timeout: a single tap long ago is forgotten */
    if (s->last_tap && !s->have_tap &&
        (float)(s->sample_clock - s->last_tap) > TAP_TIMEOUT_MS * 48.0f) {
        s->last_tap = 0;
    }
}

static void dl_tap(dl_t *s)
{
    if (s->last_tap) {
        float dt_ms = (float)(s->sample_clock - s->last_tap) / 48.0f;
        if (dt_ms >= TAP_MIN_MS && dt_ms <= TAP_MAX_MS) {
            if (s->n_intervals < 3) s->intervals[s->n_intervals++] = dt_ms;
            else { s->intervals[0] = s->intervals[1]; s->intervals[1] = s->intervals[2]; s->intervals[2] = dt_ms; }
            float sum = 0.0f;
            for (int i = 0; i < s->n_intervals; i++) sum += s->intervals[i];
            s->tap_ms = sum / (float)s->n_intervals;
            s->have_tap = true;
            s->beat_phase = 0.0f; s->beat_flash = 1.0f;
        } else if (dt_ms > TAP_MAX_MS) {
            s->n_intervals = 0; /* too slow: restart the sequence */
        }
    }
    s->last_tap = s->sample_clock;
}

static void dl_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    dl_t *s = st;
    if (fs == EP_FS_RIGHT) {
        if (ev == EP_FS_SHORT_PRESS) dl_tap(s);
        else if (ev == EP_FS_LONG_PRESS) { s->have_tap = false; s->n_intervals = 0; s->last_tap = 0; }
    } else if (fs == EP_FS_LEFT) {
        if (ev == EP_FS_SHORT_PRESS) s->freeze = !s->freeze;
        else if (ev == EP_FS_HOLD_START) s->hold_freeze = true;
        else if (ev == EP_FS_HOLD_END) s->hold_freeze = false;
    }
}

static void dl_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    dl_t *s = st;
    s->beat_flash *= 0.80f;               /* called at ~50 Hz -> ~100 ms decay */
    float fb_norm = (s->freeze || s->hold_freeze) ? 1.0f : s->fb_s;
    for (int i = 0; i < 7; i++) {
        float f = fb_norm * 7.0f - (float)i; if (f < 0) f = 0; if (f > 1) f = 1;
        /* feedback bar in dim blue, brightened by the beat flash (white-blue) */
        float base = 0.15f + 0.35f * f;
        float fl = s->beat_flash;
        leds[i].r = (uint8_t)(255.0f * fl * (0.4f + 0.6f * f));
        leds[i].g = (uint8_t)(40.0f * base + 180.0f * fl);
        leds[i].b = (uint8_t)(255.0f * (base + (1.0f - base) * fl));
    }
    leds[7] = (s->freeze || s->hold_freeze) ? (ep_led_rgb_t){0, 230, 230} : (ep_led_rgb_t){0, 10, 10};
}

static void dl_status(void *st, ep_status_t *o)
{
    dl_t *s = st;
    memset(o, 0, sizeof(*o));
    float ms = s->delay_cur / 48.0f;
    o->bpm = ms > 0 ? 60000.0f / ms : 0.0f;
    snprintf(o->text, sizeof(o->text), "%.0f ms  %.1f BPM%s%s", ms, o->bpm,
             s->have_tap ? " (tap)" : "", (s->freeze || s->hold_freeze) ? "  FREEZE" : "");
    o->level_db = 20.0f * log10f(s->wet_peak + 1e-9f);
}

static void dl_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    dl_t *s = st;
    if (pot == 0) { if (s->have_tap) snprintf(buf, len, "%.0f ms (tap)", s->tap_ms); else snprintf(buf, len, "%.0f ms", time_pot_ms(v)); }
    else if (pot == 1) snprintf(buf, len, "%.0f %%", 95.0f * v);
    else snprintf(buf, len, "%.0f %%", 100.0f * v);
}

static int32_t dl_get_param(void *st, int idx) { (void)idx; return ((dl_t *)st)->freeze; }
static void dl_set_param(void *st, int idx, int32_t v) { if (idx == 0) ((dl_t *)st)->freeze = v != 0; }

static const ep_param_desc_t dl_params[] = {
    { "Freeze", EP_PARAM_TOGGLE, 0, 1, 0, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.delay",
    .name = "Tape Delay",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Delay",
    .pot_names = { "Time", "Feedback", "Mix" },
    .pot_fmt = { EP_POT_FMT_MS, EP_POT_FMT_PERCENT, EP_POT_FMT_PERCENT },
    .fs_left_label = "Freeze",
    .fs_right_label = "Tap",
    .params = dl_params,
    .param_count = 1,
    .init = dl_init,
    .deinit = dl_deinit,
    .process_block = dl_process,
    .on_footswitch = dl_fs,
    .update_leds = dl_leds,
    .get_status_text = dl_status,
    .format_pot = dl_fmt_pot,
    .get_param = dl_get_param,
    .set_param = dl_set_param,
};
