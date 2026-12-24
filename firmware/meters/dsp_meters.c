/**
 * @file dsp_meters.c
 * @brief Always-on background TUNER (pre-FX dry input) and LEVEL meter (post-FX output).
 *
 * TUNER: YIN pitch detector (same algorithm as fx_tuner.c) on audio decimated by 6
 *        (8 kHz), 1024-sample window (~128 ms), updated every 512 input samples.
 * LEVEL: RMS over a ~300 ms exponential window and a peak follower with ~0.5 s release,
 *        mapped to 8 LEDs from -48 dBFS to 0 dBFS: LEDs 0-4 green, 5-6 yellow, 7 red,
 *        LED 7 latches bright red for ~1 s after a peak >= -0.5 dBFS (clip).
 * License: MIT
 */
#include "dsp_meters.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define DECIM   6
#define YIN_N   1024
#define YIN_W   512
#define TAU_MIN 6
#define TAU_MAX 150
#define RING    (YIN_N * DECIM)
#define HOP     512

struct ep_meters {
    /* tuner */
    float   *ring;
    float   *yin;
    float   *d;
    uint32_t ring_wr, since_hop;
    float    lp1, lp2, lp_a;
    float    freq, freq_s, conf, cents, a4;
    int      note_midi, silent_hops;
    bool     have_pitch;
    uint32_t since_pitch_blocks;
    /* level */
    float    ms;          /* mean square */
    float    peak;        /* linear */
    float    peak_hold;
    int      clip_timer;  /* samples remaining */
    ep_led_mode_t led_mode;
};

static inline float flush_dn(float v) { return (fabsf(v) < 1.0e-20f) ? 0.0f : v; }
static inline float safe(float v) { return isfinite(v) ? v : 0.0f; }

ep_meters_t *ep_meters_create(void)
{
    ep_meters_t *m = (ep_meters_t *)calloc(1, sizeof(ep_meters_t));
    if (!m) return NULL;
    m->ring = (float *)calloc(RING, sizeof(float));
    m->yin  = (float *)calloc(YIN_N, sizeof(float));
    m->d    = (float *)calloc(TAU_MAX + 2, sizeof(float));
    if (!m->ring || !m->yin || !m->d) { ep_meters_destroy(m); return NULL; }
    ep_meters_reset(m);
    return m;
}

void ep_meters_destroy(ep_meters_t *m)
{
    if (!m) return;
    free(m->ring); free(m->yin); free(m->d); free(m);
}

void ep_meters_reset(ep_meters_t *m)
{
    memset(m->ring, 0, RING * sizeof(float));
    m->ring_wr = m->since_hop = 0;
    m->lp1 = m->lp2 = 0.0f;
    m->lp_a = expf(-2.0f * (float)EP_PI * 1200.0f / (float)EP_SAMPLE_RATE);
    m->freq = m->freq_s = m->conf = m->cents = 0.0f;
    m->a4 = 440.0f;
    m->note_midi = -1;
    m->silent_hops = 0;
    m->have_pitch = false;
    m->ms = m->peak = m->peak_hold = 0.0f;
    m->clip_timer = 0;
}

static void build_window(ep_meters_t *m)
{
    for (int i = 0; i < YIN_N; i++) {
        uint32_t idx = (m->ring_wr + (uint32_t)(i * DECIM)) % RING;
        m->yin[i] = m->ring[idx];
    }
    float mean = 0.0f;
    for (int i = 0; i < YIN_N; i++) mean += m->yin[i];
    mean /= (float)YIN_N;
    for (int i = 0; i < YIN_N; i++) m->yin[i] -= mean;
}

static float yin_detect(ep_meters_t *m, float *conf)
{
    const float *x = m->yin;
    float *d = m->d;
    d[0] = 0.0f;
    for (int tau = 1; tau <= TAU_MAX + 1; tau++) {
        float acc = 0.0f;
        for (int j = 0; j < YIN_W; j++) {
            float diff = x[j] - x[j + tau];
            acc += diff * diff;
        }
        d[tau] = acc;
    }
    float running = 0.0f;
    float cm[TAU_MAX + 2];
    cm[0] = 1.0f;
    for (int tau = 1; tau <= TAU_MAX + 1; tau++) {
        running += d[tau];
        cm[tau] = running > 0.0f ? d[tau] * (float)tau / running : 1.0f;
    }
    const float thr = 0.12f;
    int best = -1;
    for (int tau = TAU_MIN; tau <= TAU_MAX; tau++) {
        if (cm[tau] < thr) {
            while (tau + 1 <= TAU_MAX && cm[tau + 1] < cm[tau]) tau++;
            best = tau;
            break;
        }
    }
    if (best < 0) {
        float mn = 1e30f;
        for (int tau = TAU_MIN; tau <= TAU_MAX; tau++) if (cm[tau] < mn) { mn = cm[tau]; best = tau; }
        if (mn > 0.35f) { *conf = 0.0f; return 0.0f; }
    }
    float better = (float)best;
    if (best > 1 && best < TAU_MAX + 1) {
        float a = d[best - 1], b = d[best], cc = d[best + 1];
        float den = 2.0f * (2.0f * b - a - cc);
        if (fabsf(den) > 1e-12f) better += (cc - a) / den;
    }
    *conf = 1.0f - cm[best];
    if (better <= 0.0f) return 0.0f;
    return (float)EP_SAMPLE_RATE / (float)DECIM / better;
}

static void analyze(ep_meters_t *m)
{
    build_window(m);
    float energy = 0.0f;
    for (int i = 0; i < YIN_N; i++) energy += m->yin[i] * m->yin[i];
    energy = sqrtf(energy / (float)YIN_N);
    float conf = 0.0f;
    float f = (energy < 0.002f) ? 0.0f : yin_detect(m, &conf);
    if (f > 0.0f) {
        if (m->have_pitch && fabsf(f / m->freq_s - 1.0f) < 0.06f) m->freq_s += 0.35f * (f - m->freq_s);
        else m->freq_s = f;
        m->freq = m->freq_s;
        m->conf = conf;
        m->have_pitch = true;
        m->silent_hops = 0;
    } else {
        if (++m->silent_hops > 8) { m->have_pitch = false; m->conf = 0.0f; }
    }
    if (m->have_pitch && m->freq > 0.0f) {
        float midi = 69.0f + 12.0f * log2f(m->freq / m->a4);
        int nm = (int)lrintf(midi);
        m->note_midi = nm;
        m->cents = 100.0f * (midi - (float)nm);
    }
}

void ep_meters_feed_input(ep_meters_t *m, const float *dry, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        float x = safe(dry[i]);
        m->lp1 = flush_dn(m->lp1 + (1.0f - m->lp_a) * (x - m->lp1));
        m->lp2 = flush_dn(m->lp2 + (1.0f - m->lp_a) * (m->lp1 - m->lp2));
        m->ring[m->ring_wr] = m->lp2;
        m->ring_wr = (m->ring_wr + 1) % RING;
        if (++m->since_hop >= HOP) { m->since_hop = 0; analyze(m); }
    }
}

void ep_meters_feed_output(ep_meters_t *m, const float *wet, uint32_t n)
{
    const float fs = (float)EP_SAMPLE_RATE;
    const float rms_a = 1.0f - expf(-1.0f / (0.150f * fs));
    const float pk_rel = expf(-1.0f / (0.500f * fs));
    const float hold_rel = expf(-1.0f / (1.500f * fs));
    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = safe(wet[i]);
        m->ms += rms_a * (x * x - m->ms);
        float ax = fabsf(x);
        if (ax > pk) pk = ax;
    }
    m->ms = flush_dn(m->ms);
    m->peak = (pk > m->peak) ? pk : m->peak * powf(pk_rel, (float)n);
    m->peak_hold = (pk > m->peak_hold) ? pk : m->peak_hold * powf(hold_rel, (float)n);
    m->peak = flush_dn(m->peak);
    m->peak_hold = flush_dn(m->peak_hold);
    if (pk >= 0.944f) m->clip_timer = (int)fs;           /* >= -0.5 dBFS: hold 1 s */
    else if (m->clip_timer > 0) { m->clip_timer -= (int)n; if (m->clip_timer < 0) m->clip_timer = 0; }
}

void ep_meters_set_led_mode(ep_meters_t *m, ep_led_mode_t mode)
{
    m->led_mode = (mode == EP_LED_MODE_TUNER) ? EP_LED_MODE_TUNER : EP_LED_MODE_LEVEL;
}
void ep_meters_toggle_led_mode(ep_meters_t *m)
{
    m->led_mode = (m->led_mode == EP_LED_MODE_LEVEL) ? EP_LED_MODE_TUNER : EP_LED_MODE_LEVEL;
}
void ep_meters_set_a4(ep_meters_t *m, float a4) { if (a4 > 400.0f && a4 < 480.0f) m->a4 = a4; }

static float db_of(float lin) { return 20.0f * log10f(lin + 1e-9f); }

static void leds_level(const ep_meters_t *m, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    /* use the louder of RMS and (peak - 3 dB) so transients show but RMS sets the body */
    float db = db_of(sqrtf(m->ms));
    float pk = db_of(m->peak) - 3.0f;
    if (pk > db) db = pk;
    float norm = (db + 48.0f) / 48.0f;       /* -48 dBFS .. 0 dBFS */
    if (norm < 0.0f) { norm = 0.0f; }
    if (norm > 1.0f) { norm = 1.0f; }
    float lit = norm * 8.0f;
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float f = lit - (float)i;
        if (f < 0.0f) { f = 0.0f; }
        if (f > 1.0f) { f = 1.0f; }
        ep_led_rgb_t col = (i < 5) ? (ep_led_rgb_t){ 0, 255, 40 }
                         : (i < 7) ? (ep_led_rgb_t){ 255, 210, 0 }
                                   : (ep_led_rgb_t){ 255, 0, 0 };
        float dim = 0.04f;                   /* unlit LEDs barely glow */
        leds[i].r = (uint8_t)(col.r * (dim + (1.0f - dim) * f));
        leds[i].g = (uint8_t)(col.g * (dim + (1.0f - dim) * f));
        leds[i].b = (uint8_t)(col.b * (dim + (1.0f - dim) * f));
    }
    if (m->clip_timer > 0) leds[7] = (ep_led_rgb_t){ 255, 0, 0 };
}

static void leds_tuner(const ep_meters_t *m, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    for (int i = 0; i < EP_NUM_LEDS; i++) leds[i] = (ep_led_rgb_t){ 4, 4, 4 };
    if (!m->have_pitch) return;
    float cents = m->cents;
    float ac = fabsf(cents);
    ep_led_rgb_t col = (ac <= 3.0f) ? (ep_led_rgb_t){ 0, 255, 40 }     /* in tune: green */
                     : (ac <= 12.0f) ? (ep_led_rgb_t){ 255, 170, 0 }   /* close: amber */
                                     : (ep_led_rgb_t){ 255, 20, 0 };   /* off: red */
    /* position: -50 cents -> LED 0, 0 cents -> between LED 3 and 4, +50 -> LED 7 */
    if (ac <= 3.0f) {
        leds[3] = col; leds[4] = col;
        return;
    }
    float pos = (cents + 50.0f) / 100.0f * 7.0f;
    if (pos < 0.0f) { pos = 0.0f; }
    if (pos > 7.0f) { pos = 7.0f; }
    int idx = (int)lrintf(pos);
    leds[idx] = col;
    /* dim centre markers so the target is visible */
    if (idx != 3) leds[3] = (ep_led_rgb_t){ 0, 30, 6 };
    if (idx != 4) leds[4] = (ep_led_rgb_t){ 0, 30, 6 };
}

static const char *const note_names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

void ep_meters_get_state(ep_meters_t *m, ep_meters_state_t *o)
{
    memset(o, 0, sizeof(*o));
    o->tuner_valid = m->have_pitch;
    o->tuner_hz = m->have_pitch ? m->freq : 0.0f;
    o->tuner_cents = m->have_pitch ? m->cents : 0.0f;
    o->tuner_midi = m->have_pitch ? m->note_midi : -1;
    o->tuner_conf = m->conf;
    o->a4 = m->a4;
    if (m->have_pitch && m->note_midi >= 0) {
        int midi_c = m->note_midi > 127 ? 127 : m->note_midi;
        int nn = midi_c % 12, oct = midi_c / 12 - 1;
        snprintf(o->tuner_note, sizeof(o->tuner_note), "%s%d", note_names[nn], oct);
    } else {
        snprintf(o->tuner_note, sizeof(o->tuner_note), "--");
    }
    o->rms_db = db_of(sqrtf(m->ms));
    o->peak_db = db_of(m->peak);
    o->peak_hold_db = db_of(m->peak_hold);
    if (o->rms_db < -120.0f) { o->rms_db = -120.0f; }
    if (o->peak_db < -120.0f) { o->peak_db = -120.0f; }
    if (o->peak_hold_db < -120.0f) { o->peak_hold_db = -120.0f; }
    o->clip = m->clip_timer > 0;
    o->led_mode = m->led_mode;
    if (m->led_mode == EP_LED_MODE_TUNER) leds_tuner(m, o->leds);
    else leds_level(m, o->leds);
}
