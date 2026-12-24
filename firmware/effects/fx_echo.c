/**
 * @file fx_echo.c
 * @brief Warm tape echo with wow & flutter and low-pass feedback for esp-pedal.
 *
 * Pots : 1 Time     - 60 ms .. 1000 ms (log)
 *        2 Feedback - 0 .. 1.05 (above 1.0 the repeats slowly grow into self-oscillation,
 *                     held in check by tape saturation)
 *        3 Mix      - dry/wet, equal-power
 * Screen params: Wow 0..100 (slow ~0.6 Hz pitch drift), Flutter 0..100 (fast ~6.5 Hz),
 *                Age 0..100 (feedback low-pass 6 kHz .. 1.2 kHz + high-pass, "old tape")
 * FS_RIGHT short: tap tempo      FS_RIGHT long: clear tap
 *
 * Tape model per repeat: delay line (linear interpolation, read head modulated by wow +
 * flutter + a little noise) -> feedback HP 90 Hz -> LP (age) -> soft tape saturation.
 * Delay-time changes are slewed, so turning TIME bends the pitch like a tape machine.
 * License: MIT
 */
#include "../sdk/esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define ECHO_MAX_S 1.3f

typedef struct {
    const ep_host_t *host;
    float   *buf;
    uint32_t len, wr;
    float    delay_cur, delay_tgt;
    float    lp, lp_a, hp_x1, hp_y1, hp_a;
    float    fb_s, mix_s;
    float    wow_ph, fl_ph;
    uint32_t rng;
    float    noise;
    int      wow, flutter, age;
    /* tap tempo */
    uint64_t clock, last_tap;
    float    intervals[3];
    int      n_int;
    bool     have_tap;
    float    tap_ms;
    float    wet_peak;
} ec_t;

static inline float flush_dn(float v) { return (fabsf(v) < 1.0e-20f) ? 0.0f : v; }
static inline float safe(float v) { return isfinite(v) ? v : 0.0f; }

static void *ec_init(const ep_host_t *host)
{
    ec_t *s = (ec_t *)ep_alloc_internal(host, sizeof(ec_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    s->len = (uint32_t)(ECHO_MAX_S * EP_SAMPLE_RATE) + 8;
    s->buf = (float *)ep_alloc_psram(host, s->len * sizeof(float));
    if (!s->buf) { host->release(s); return NULL; }
    memset(s->buf, 0, s->len * sizeof(float));
    s->hp_a = expf(-2.0f * (float)EP_PI * 90.0f / (float)EP_SAMPLE_RATE);
    s->wow = 35; s->flutter = 25; s->age = 45;
    s->rng = 0x1234567u;
    s->delay_cur = -1.0f;
    return s;
}

static void ec_deinit(void *st)
{
    ec_t *s = st;
    if (!s) return;
    s->host->release(s->buf);
    s->host->release(s);
}

static inline float ec_read(const ec_t *s, float delay)
{
    float rp = (float)s->wr - delay;
    while (rp < 0.0f) rp += (float)s->len;
    while (rp >= (float)s->len) rp -= (float)s->len;
    uint32_t i0 = (uint32_t)rp;
    if (i0 >= s->len) i0 = 0;
    float fr = rp - (float)i0;
    uint32_t i1 = i0 + 1; if (i1 >= s->len) i1 = 0;
    return s->buf[i0] + fr * (s->buf[i1] - s->buf[i0]);
}

static float ec_time_ms(float p) { return 60.0f * powf(1000.0f / 60.0f, p); }

static void ec_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *c)
{
    ec_t *s = st;
    const float fs = (float)EP_SAMPLE_RATE;
    float ms = s->have_tap ? s->tap_ms : ec_time_ms(c->pot[0]);
    s->delay_tgt = ms * 0.001f * fs;
    if (s->delay_cur < 0.0f) { s->delay_cur = s->delay_tgt; s->fb_s = c->pot[1]; s->mix_s = c->pot[2]; }

    float age = (float)s->age / 100.0f;
    float lp_fc = 6000.0f * powf(1200.0f / 6000.0f, age);
    s->lp_a = expf(-2.0f * (float)EP_PI * lp_fc / fs);
    float wow_amt = (float)s->wow / 100.0f * 0.006f;       /* +-0.6 % max */
    float fl_amt  = (float)s->flutter / 100.0f * 0.0018f;  /* +-0.18 % max */
    const float slew = 0.0003f;
    float wet_pk = 0.0f;

    for (uint32_t i = 0; i < n; i++) {
        s->fb_s  += 0.01f * (c->pot[1] - s->fb_s);
        s->mix_s += 0.01f * (c->pot[2] - s->mix_s);
        s->delay_cur += slew * (s->delay_tgt - s->delay_cur);

        /* wow + flutter + tape noise modulation of the read head */
        s->wow_ph += 0.6f / fs; if (s->wow_ph >= 1.0f) s->wow_ph -= 1.0f;
        s->fl_ph  += 6.5f / fs; if (s->fl_ph  >= 1.0f) s->fl_ph  -= 1.0f;
        s->rng = s->rng * 1664525u + 1013904223u;
        float wn = ((float)(s->rng >> 8) / 8388608.0f) - 1.0f;
        s->noise = flush_dn(s->noise + 0.002f * (wn - s->noise));
        float wow = sinf(2.0f * (float)EP_PI * s->wow_ph) + 0.35f * sinf(4.0f * (float)EP_PI * s->wow_ph + 1.0f);
        float flt = sinf(2.0f * (float)EP_PI * s->fl_ph) + 0.3f * s->noise * 10.0f;
        float mod = 1.0f + wow_amt * wow + fl_amt * flt;
        float dly = s->delay_cur * mod;
        if (dly < 2.0f) dly = 2.0f;
        if (dly > (float)(s->len - 4)) dly = (float)(s->len - 4);

        float d = ec_read(s, dly);

        /* tape feedback path: HP -> LP -> saturation */
        float hp = d - s->hp_x1 + s->hp_a * s->hp_y1;
        s->hp_x1 = d; s->hp_y1 = flush_dn(hp);
        s->lp = flush_dn((1.0f - s->lp_a) * hp + s->lp_a * s->lp);
        float fb = 1.05f * s->fb_s;
        float fbs = tanhf(s->lp * fb * 1.3f) / 1.3f;

        float x = safe(in[i]);
        /* record head saturation */
        float wb = tanhf((x + fbs) * 1.1f) / 1.1f;
        s->buf[s->wr] = flush_dn(wb);
        s->wr = (s->wr + 1) % s->len;

        float m = s->mix_s;
        float y = cosf(0.5f * (float)EP_PI * m) * x + sinf(0.5f * (float)EP_PI * m) * d * 1.1f;
        if (y > 1.0f) y = 1.0f; else if (y < -1.0f) y = -1.0f;
        out[i] = safe(y);
        float ad = fabsf(d); if (ad > wet_pk) wet_pk = ad;
    }
    s->clock += n;
    s->wet_peak = wet_pk > s->wet_peak ? wet_pk : s->wet_peak * 0.99f;
}

static void ec_tap(ec_t *s)
{
    if (s->last_tap) {
        float dt = (float)(s->clock - s->last_tap) / 48.0f;
        if (dt >= 60.0f && dt <= 1000.0f) {
            if (s->n_int < 3) s->intervals[s->n_int++] = dt;
            else { s->intervals[0] = s->intervals[1]; s->intervals[1] = s->intervals[2]; s->intervals[2] = dt; }
            float sum = 0.0f;
            for (int i = 0; i < s->n_int; i++) sum += s->intervals[i];
            s->tap_ms = sum / (float)s->n_int;
            s->have_tap = true;
        } else if (dt > 1000.0f) {
            s->n_int = 0;
        }
    }
    s->last_tap = s->clock;
}

static void ec_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    ec_t *s = st;
    if (fs != EP_FS_RIGHT) return;
    if (ev == EP_FS_SHORT_PRESS) ec_tap(s);
    else if (ev == EP_FS_LONG_PRESS) { s->have_tap = false; s->n_int = 0; s->last_tap = 0; }
}

static void ec_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    ec_t *s = st;
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float f = s->fb_s * 8.0f - (float)i; if (f < 0) f = 0; if (f > 1) f = 1;
        leds[i] = (ep_led_rgb_t){ (uint8_t)(255 * f), (uint8_t)(150 * f), (uint8_t)(40 * f) };
    }
}

static void ec_status(void *st, ep_status_t *o)
{
    ec_t *s = st;
    memset(o, 0, sizeof(*o));
    float ms = s->delay_cur / 48.0f;
    o->bpm = ms > 0.0f ? 60000.0f / ms : 0.0f;
    snprintf(o->text, sizeof(o->text), "%.0f ms  Wow %d  Flutter %d  Age %d%s", ms, s->wow, s->flutter, s->age,
             s->have_tap ? " (tap)" : "");
    o->level_db = 20.0f * log10f(s->wet_peak + 1e-9f);
}

static void ec_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    ec_t *s = st;
    if (pot == 0) { if (s->have_tap) snprintf(buf, len, "%.0f ms (tap)", s->tap_ms); else snprintf(buf, len, "%.0f ms", ec_time_ms(v)); }
    else if (pot == 1) snprintf(buf, len, "%.0f %%", 105.0f * v);
    else snprintf(buf, len, "%.0f %%", 100.0f * v);
}

static int32_t ec_get_param(void *st, int idx) { ec_t *s = st; return idx == 0 ? s->wow : idx == 1 ? s->flutter : s->age; }
static void ec_set_param(void *st, int idx, int32_t v)
{
    ec_t *s = st;
    int c = v < 0 ? 0 : v > 100 ? 100 : (int)v;
    if (idx == 0) s->wow = c; else if (idx == 1) s->flutter = c; else if (idx == 2) s->age = c;
}

static const ep_param_desc_t ec_params[] = {
    { "Wow",     EP_PARAM_RANGE, 0, 100, 35, NULL, 0 },
    { "Flutter", EP_PARAM_RANGE, 0, 100, 25, NULL, 0 },
    { "Age",     EP_PARAM_RANGE, 0, 100, 45, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.echo",
    .name = "Echo",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Delay",
    .pot_names = { "Time", "Feedback", "Mix" },
    .pot_fmt = { EP_POT_FMT_MS, EP_POT_FMT_PERCENT, EP_POT_FMT_PERCENT },
    .fs_left_label = "-",
    .fs_right_label = "Tap",
    .params = ec_params,
    .param_count = 3,
    .init = ec_init,
    .deinit = ec_deinit,
    .process_block = ec_process,
    .on_footswitch = ec_fs,
    .update_leds = ec_leds,
    .get_status_text = ec_status,
    .format_pot = ec_fmt_pot,
    .get_param = ec_get_param,
    .set_param = ec_set_param,
};
