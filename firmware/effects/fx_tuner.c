/**
 * @file fx_tuner.c
 * @brief Chromatic guitar tuner using the YIN pitch detector (48 kHz).
 *
 * Pots : 1 Output    - 0 = mute while tuning, 1 = passthrough (continuous blend)
 *        2 Reference - A4 = 432 .. 448 Hz
 *        3 LED Brightness
 * LEDs : classic tuning bar - center (LED 4+5) green when in tune,
 *        left side red = flat, right side blue = sharp; the farther off, the
 *        more LEDs light. All LEDs dim when no pitch is detected.
 * Screen telemetry: note name (e.g. "A2"), cents, detected frequency.
 *
 * YIN runs on audio decimated by 6 (8 kHz) over a 1024-sample window
 * (~128 ms), updated every 512 input samples (~10.7 ms). Range ~55 Hz..1.3 kHz.
 */
#include "../sdk/esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define DECIM      6
#define YIN_N      1024            /* decimated samples in analysis window */
#define YIN_W      512             /* integration window */
#define TAU_MIN    6               /* 8000/6 = 1333 Hz */
#define TAU_MAX    150             /* 8000/150 = 53 Hz */
#define RING       (YIN_N * DECIM)
#define HOP        512             /* input samples between analyses */

typedef struct {
    const ep_host_t *host;
    float   *ring;         /* raw input ring */
    uint32_t ring_wr;
    uint32_t since_hop;
    float   *yin;          /* decimated window + scratch, internal SRAM */
    float   *d;            /* difference function */
    float    lp1, lp2;     /* anti-alias before decimation */
    float    lp_a;
    uint32_t phase;
    float    freq, freq_s, conf;
    int      silent_hops;
    float    a4, bright, out_gain;
    float    cents;
    int      note_midi;
    bool     have_pitch;
    float    in_peak;
} tn_t;

static void *tn_init(const ep_host_t *host)
{
    tn_t *s = (tn_t *)ep_alloc_internal(host, sizeof(tn_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    s->ring = (float *)ep_alloc_internal(host, RING * sizeof(float));
    s->yin  = (float *)ep_alloc_internal(host, YIN_N * sizeof(float));
    s->d    = (float *)ep_alloc_internal(host, (TAU_MAX + 2) * sizeof(float));
    if (!s->ring || !s->yin || !s->d) return NULL;
    memset(s->ring, 0, RING * sizeof(float));
    s->lp_a = expf(-2.0f * (float)EP_PI * 1200.0f / (float)EP_SAMPLE_RATE);
    s->a4 = 440.0f;
    s->note_midi = -1;
    return s;
}

static void tn_deinit(void *st)
{
    tn_t *s = st;
    if (!s) return;
    s->host->release(s->ring);
    s->host->release(s->yin);
    s->host->release(s->d);
    s->host->release(s);
}

/* Build decimated window (oldest..newest) from the raw ring with the
 * already-applied 2-pole low-pass. */
static void build_window(tn_t *s)
{
    /* ring_wr points to the next write = oldest sample */
    for (int i = 0; i < YIN_N; i++) {
        uint32_t idx = (s->ring_wr + (uint32_t)(i * DECIM)) % RING;
        s->yin[i] = s->ring[idx];
    }
    /* remove mean */
    float m = 0.0f;
    for (int i = 0; i < YIN_N; i++) m += s->yin[i];
    m /= (float)YIN_N;
    for (int i = 0; i < YIN_N; i++) s->yin[i] -= m;
}

static float yin_detect(tn_t *s, float *conf)
{
    const float *x = s->yin;
    float *d = s->d;
    d[0] = 0.0f;
    for (int tau = 1; tau <= TAU_MAX + 1; tau++) {
        float acc = 0.0f;
        for (int j = 0; j < YIN_W; j++) {
            float diff = x[j] - x[j + tau];
            acc += diff * diff;
        }
        d[tau] = acc;
    }
    /* cumulative mean normalized difference */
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
    if (best < 0) { /* no clear periodicity: take global min if good enough */
        float mn = 1e30f;
        for (int tau = TAU_MIN; tau <= TAU_MAX; tau++) if (cm[tau] < mn) { mn = cm[tau]; best = tau; }
        if (mn > 0.35f) { *conf = 0.0f; return 0.0f; }
    }
    /* parabolic interpolation on the raw difference function (less biased
     * than interpolating the cumulative-mean-normalised curve) */
    float better = (float)best;
    if (best > 1 && best < TAU_MAX + 1) {
        float a = d[best - 1], b = d[best], c = d[best + 1];
        float den = 2.0f * (2.0f * b - a - c);
        if (fabsf(den) > 1e-12f) better += (c - a) / den; /* parabolic vertex offset */
    }
    *conf = 1.0f - cm[best];
    return (float)EP_SAMPLE_RATE / (float)DECIM / better;
}

static void analyze(tn_t *s)
{
    build_window(s);
    float energy = 0.0f;
    for (int i = 0; i < YIN_N; i++) energy += s->yin[i] * s->yin[i];
    energy = sqrtf(energy / (float)YIN_N);
    float conf = 0.0f;
    float f = (energy < 0.002f) ? 0.0f : yin_detect(s, &conf);
    if (f > 0.0f) {
        if (s->have_pitch && fabsf(f / s->freq_s - 1.0f) < 0.06f) s->freq_s += 0.35f * (f - s->freq_s);
        else s->freq_s = f;
        s->freq = s->freq_s;
        s->conf = conf;
        s->have_pitch = true;
        s->silent_hops = 0;
    } else {
        if (++s->silent_hops > 8) { s->have_pitch = false; s->conf = 0.0f; }
    }
    if (s->have_pitch) {
        float midi = 69.0f + 12.0f * log2f(s->freq / s->a4);
        int nm = (int)lrintf(midi);
        s->note_midi = nm;
        s->cents = 100.0f * (midi - (float)nm);
    }
}

static void tn_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *c)
{
    tn_t *s = st;
    s->out_gain = c->pot[0];
    s->a4 = 432.0f + 16.0f * c->pot[1];
    s->bright = c->pot[2];
    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float x = in[i];
        out[i] = x * s->out_gain;
        float ax = fabsf(x); if (ax > pk) pk = ax;
        /* 2-pole LP then keep every DECIM-th sample (stored at full rate in ring
         * so the window builder can pick decimated samples) */
        s->lp1 += (1.0f - s->lp_a) * (x - s->lp1);
        s->lp2 += (1.0f - s->lp_a) * (s->lp1 - s->lp2);
        s->ring[s->ring_wr] = s->lp2;
        s->ring_wr = (s->ring_wr + 1) % RING;
        if (++s->since_hop >= HOP) { s->since_hop = 0; analyze(s); }
    }
    s->in_peak = pk > s->in_peak ? pk : s->in_peak * 0.995f;
    /* recompute cents when the reference changes between analyses */
    if (s->have_pitch) {
        float midi = 69.0f + 12.0f * log2f(s->freq / s->a4);
        int nm = (int)lrintf(midi);
        s->note_midi = nm;
        s->cents = 100.0f * (midi - (float)nm);
    }
}

static void tn_fs(void *st, ep_fs_id_t fs, ep_fs_event_t ev)
{
    (void)st; (void)fs; (void)ev; /* tuner uses the footswitches for preset navigation in the OS */
}

static const char *note_names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

static void note_name(int midi, char *buf, size_t len)
{
    if (midi < 0 || midi > 127) { snprintf(buf, len, "--"); return; }
    snprintf(buf, len, "%s%d", note_names[midi % 12], midi / 12 - 1);
}

static void tn_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    tn_t *s = st;
    float b = 0.05f + 0.95f * s->bright;
    for (int i = 0; i < EP_NUM_LEDS; i++) leds[i] = (ep_led_rgb_t){0, 0, 0};
    if (!s->have_pitch) {
        for (int i = 0; i < EP_NUM_LEDS; i++) leds[i] = (ep_led_rgb_t){(uint8_t)(10 * b), (uint8_t)(10 * b), (uint8_t)(10 * b)};
        return;
    }
    float c = s->cents;
    if (fabsf(c) <= 3.0f) {
        leds[3] = leds[4] = (ep_led_rgb_t){(uint8_t)(0), (uint8_t)(255 * b), (uint8_t)(40 * b)};
        return;
    }
    /* magnitude 3..50 cents -> 1..4 LEDs on the corresponding side */
    float m = (fabsf(c) - 3.0f) / 47.0f; if (m > 1) m = 1;
    int cnt = 1 + (int)(m * 3.0f + 0.5f); if (cnt > 4) cnt = 4;
    if (c < 0) { /* flat: red, growing from center to the left */
        for (int k = 0; k < cnt; k++) leds[3 - k] = (ep_led_rgb_t){(uint8_t)(255 * b), 0, 0};
    } else {     /* sharp: blue, growing from center to the right */
        for (int k = 0; k < cnt; k++) leds[4 + k] = (ep_led_rgb_t){0, (uint8_t)(60 * b), (uint8_t)(255 * b)};
    }
}

static void tn_status(void *st, ep_status_t *o)
{
    tn_t *s = st;
    memset(o, 0, sizeof(*o));
    if (s->have_pitch) {
        note_name(s->note_midi, o->note, sizeof(o->note));
        o->cents = s->cents;
        o->frequency_hz = s->freq;
        snprintf(o->text, sizeof(o->text), "%s  %+.1f cents  %.2f Hz  A4=%.0f", o->note, s->cents, s->freq, s->a4);
    } else {
        snprintf(o->note, sizeof(o->note), "--");
        snprintf(o->text, sizeof(o->text), "--  A4=%.0f", s->a4);
    }
    o->level_db = 20.0f * log10f(s->in_peak + 1e-9f);
}

static void tn_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, v < 0.02f ? "Mute" : "%.0f %%", 100.0f * v);
    else if (pot == 1) snprintf(buf, len, "A4 %.1f Hz", 432.0f + 16.0f * v);
    else snprintf(buf, len, "%.0f %%", 100.0f * v);
}

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.tuner",
    .name = "Chromatic Tuner",
    .author = "2bitOrNot2Bit",
    .version = "1.0.0",
    .category = "Tuner",
    .pot_names = { "Output", "Reference", "LED Bright" },
    .pot_fmt = { EP_POT_FMT_CUSTOM, EP_POT_FMT_HZ, EP_POT_FMT_PERCENT },
    .fs_left_label = "(OS)",
    .fs_right_label = "(OS)",
    .params = NULL,
    .param_count = 0,
    .init = tn_init,
    .deinit = tn_deinit,
    .process_block = tn_process,
    .on_footswitch = tn_fs,
    .update_leds = tn_leds,
    .get_status_text = tn_status,
    .format_pot = tn_fmt_pot,
    .get_param = NULL,
    .set_param = NULL,
};
