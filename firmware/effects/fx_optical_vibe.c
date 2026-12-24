/**
 * @file fx_optical_vibe.c (Optical Vibe)
 * @brief Optical Vibe: lamp/photocell 4-stage optical phaser / vibrato (v2.0.0).
 *
 * Physical model of the two published lamp/LDR optical-phaser schematics "optical vibe LFO, Lamp Driver, and LDRs"
 * and "optical vibe Phase Stage", with the measured stage data of Holmes/van Walstijn,
 * "Physical Model of the optical vibe Using a Spectral Domain Approach" (DAFx-19).
 *
 * Pots : 1 Speed     - lamp LFO rate 0.4 .. 10 Hz (log)
 *        2 Intensity - 50k Amplitude pot: how far the LFO drives the lamp around its bias
 *        3 Cho/Vib   - 0 = Chorus (dry + wet mixed, moving notches) .. 1 = Vibrato (wet only)
 * Screen params: Lamp 0..100 - lamp bias / heartbeat asymmetry trim (500-1k bias trimmer), default 70
 *                Volume 0..100 output trim, default 80.
 *
 * Signal chain (per sample, 48 kHz):
 *  1. LFO: 3-stage phase-shift oscillator. Anti-parallel diodes across the centre capacitor
 *     round the peaks (soft clip), the transistor bias makes the wave slightly lopsided, and
 *     the oscillator amplitude rises with speed, partly compensating the lamp lag (published analysis).
 *  2. Lamp driver: static bias (lamp "medium yellow-orange", ~half brightness) + Intensity * LFO.
 *     Cancel switch = lamp off (not modelled as a mode; bypass is the pedal bypass).
 *  3. Incandescent lamp (28 V / 40 mA type): filament thermal inertia, asymmetric
 *     (heating ~18 ms, cooling ~38 ms); luminance L ~ T^3.4.
 *  4. Four CdS LDRs: R = R_bright * (L / L_ref)^-0.8, clamped to the measured dark resistance.
 *     Photo-response is asymmetric: resistance falls fast when the lamp brightens (~12 ms),
 *     recovers slowly when it dims (~75 ms). Per-cell tolerance/placement mismatch.
 *     Measured original-unit LDR range (DAFx-19 Table 1): ~6-13 kOhm bright .. 2.6-4.2 MOhm dark.
 *  5. Four phase stages. Each is a Darlington phase splitter: emitter (+alpha) -> 1 uF block
 *     capacitor CDC -> LDR + 4.7k (R0); collector (-beta) -> phase capacitor Cp; both meet at
 *     the next Darlington base (bootstrapped, > 1 MOhm, treated as open).
 *        H(s) = [ (alpha*ke - beta*kc) - beta*s/w0 ] / [ 1 + s/w0 ]
 *        kc = Cp/(Cp+CDC), ke = CDC/(Cp+CDC), w0 = (CDC+Cp)/(R0*Cp*CDC)
 *     staggered phase capacitors (DAFx-19 stage order): 0.015 uF, 0.22 uF, 470 pF, 0.0047 uF.
 *     Measured gains alpha = 1.01/0.98/0.97/0.95, beta = 1.11/1.09/1.10/1.09 -> the collector
 *     side is hotter, so each stage is a mild high shelf; with CDC the 0.22 uF stage adds the
 *     low-end "throb". Discretised with the bilinear transform, pre-warped at w0, every 4 samples.
 *     Gentle asymmetric tanh per stage models the Darlington emitter-follower clipping.
 *  6. Preamp: warm Class-A transistor colour (low-mid lift around 300 Hz, mild asymmetric tanh),
 *     applied before the dry/wet split so dry and wet share the same colour.
 *  7. Output mixer: Chorus = (dry + gw*wet) with gw balancing the wet loss for deep notches;
 *     Vibrato = wet only. Subtle vintage top rolloff above ~6 kHz. DC blocker.
 * License: MIT
 */
#include "../sdk/esp_pedal_sdk.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define OV_CTRL_DECIM 4          /* optical + coefficient update every 4 samples (12 kHz) */

typedef struct {
    const ep_host_t *host;
    float x1[4], y1[4];
    float b0[4], b1[4], a1[4];
    float phase;
    float lamp_t;        /* filament temperature (normalised) */
    float ldr_lr[4];     /* log resistance state per LDR */
    float lfo_now;       /* 0..1 lamp brightness for LEDs / display */
    float lm_lp;         /* preamp low-mid lift */
    float top_lp;        /* output top rolloff */
    float dc_x, dc_y;
    float mod_lp;      /* chorus low-band modulation (throb tame) */
    float speed_s, int_s, mix_s;
    int   lamp_bias;     /* 0..100 */
    int   volume;        /* 0..100 */
    int   ctrl_ctr;
} ov_t;

/* Staggered phase capacitors, stage order of the measured unit (DAFx-19 Table 1) */
static const float ov_cp[4]  = { 15.0e-9f, 220.0e-9f, 470.0e-12f, 4.7e-9f };
#define OV_CDC 1.0e-6f                 /* emitter block capacitor, each stage */
static const float ov_alpha[4] = { 1.01f, 0.98f, 0.97f, 0.95f };  /* emitter (non-inverting) gain */
static const float ov_beta[4]  = { 1.11f, 1.09f, 1.10f, 1.09f };  /* collector (inverting) gain */
static const float ov_rmin[4]  = { 12700.0f, 6860.0f, 7690.0f, 6220.0f };       /* bright */
static const float ov_rmax[4]  = { 2.79e6f, 2.59e6f, 3.32e6f, 4.16e6f };        /* dark */
/* cell mismatch: tolerance + position in the reflective housing (+-8..12 %) */
static const float ov_cell_r[4]   = { 1.00f, 0.91f, 1.09f, 0.95f };
static const float ov_cell_up[4]  = { 1.00f, 0.90f, 1.12f, 1.05f };  /* light-on (R falling) speed */
static const float ov_cell_dn[4]  = { 1.06f, 1.00f, 0.90f, 1.10f };  /* recovery (R rising) speed */

#define OV_R6          4700.0f
#define OV_LDR_GAMMA   0.80f
#define OV_LDR_ON_S    0.012f
#define OV_LDR_OFF_S   0.075f
#define OV_LAMP_HEAT_S 0.018f
#define OV_LAMP_COOL_S 0.038f
#define OV_LAMP_EXP    3.4f
#define OV_LREF_T      0.80f     /* filament temperature that gives R_bright */
#define OV_BIAS_MIN    0.42f
#define OV_BIAS_MAX    0.58f

#define OV_PRE_DRIVE   1.25f
#define OV_PRE_ASYM    0.10f
#define OV_LM_BOOST    0.28f
#define OV_STAGE_DRIVE 0.22f     /* gentle per-stage Darlington colour */
#define OV_STAGE_ASYM  0.06f
#define OV_WET_BAL     1.12f     /* chorus mixer balance: wet lost a little in the 4 stages */
#define OV_LOW_KEEP    0.85f     /* fraction of low chorus modulation kept at Intensity 100 % */
#define OV_LOW_FC      300.0f    /* Hz, low-band split for the throb tame */
#define OV_MAKEUP      1.47f     /* +2.4 dB over v2.0.0 first cut: default chorus ~ +0.6 dB vs dry */

static inline float flush_dn(float v) { return (fabsf(v) < 1.0e-20f) ? 0.0f : v; }
static inline float safe(float v) { return isfinite(v) ? v : 0.0f; }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void *ov_init(const ep_host_t *host)
{
    ov_t *s = (ov_t *)ep_alloc_internal(host, sizeof(ov_t));
    if (!s) return NULL;
    memset(s, 0, sizeof(*s));
    s->host = host;
    s->lamp_bias = 70;
    s->volume = 80;
    s->lamp_t = 0.5f;
    for (int k = 0; k < 4; k++) {
        s->ldr_lr[k] = logf(sqrtf(ov_rmin[k] * ov_rmax[k]) * 0.1f);
        s->b0[k] = 1.0f; s->b1[k] = 0.0f; s->a1[k] = 0.0f;
    }
    s->speed_s = -1.0f;
    s->ctrl_ctr = 0;
    return s;
}

static void ov_deinit(void *st) { ov_t *s = st; if (s) s->host->release(s); }

static float ov_speed_hz(float p) { return 0.40f * powf(25.0f, clampf(p, 0.0f, 1.0f)); }

/* Phase-shift oscillator waveform: skewed sine, diode-rounded peaks, lopsided halves. */
static float ov_lfo(float ph, float asym)
{
    const float skew = 0.10f + 0.22f * asym;
    float x = sinf(2.0f * (float)EP_PI * ph + skew * sinf(2.0f * (float)EP_PI * ph));
    float c = 0.78f;
    float y = (x >= 0.0f) ? tanhf(x / c) * c : tanhf(x / (c * 1.18f)) * (c * 1.18f);
    return y / 0.80f;   /* ~ +/-1 */
}

static void ov_update_control(ov_t *s, float fs)
{
    const float fsc = fs / (float)OV_CTRL_DECIM;
    const float asym = (float)s->lamp_bias / 100.0f;
    float rate = ov_speed_hz(s->speed_s);
    float depth = clampf(s->int_s, 0.0f, 1.0f);

    s->phase += rate / fsc;
    if (s->phase >= 1.0f) s->phase -= 1.0f;

    /* LFO amplitude grows with speed (published analysis), compensating part of the lamp lag */
    float spd_comp = 1.0f + 0.45f * (rate / 10.0f);
    float lfo = ov_lfo(s->phase, asym) * spd_comp;

    /* lamp driver: bias trimmer + intensity-scaled LFO; lamp current cannot go negative */
    float bias = OV_BIAS_MIN + (OV_BIAS_MAX - OV_BIAS_MIN) * asym;
    float drive = bias + depth * 0.46f * lfo;
    if (drive < 0.0f) drive = 0.0f;

    float tau = (drive > s->lamp_t) ? OV_LAMP_HEAT_S : OV_LAMP_COOL_S;
    float a = 1.0f - expf(-1.0f / (tau * fsc));
    s->lamp_t = flush_dn(s->lamp_t + a * (drive - s->lamp_t));

    float L = powf(fmaxf(s->lamp_t, 1.0e-3f), OV_LAMP_EXP);
    float Lref = powf(OV_LREF_T, OV_LAMP_EXP);
    float ratio = fmaxf(L / Lref, 1.0e-4f);
    float lr_base = -OV_LDR_GAMMA * logf(ratio);   /* log(R / R_bright) */

    float acc = 0.0f;
    for (int k = 0; k < 4; k++) {
        float lrb = logf(ov_rmin[k] * ov_cell_r[k]);
        float target = lrb + lr_base;
        float lmax = logf(ov_rmax[k]);
        float lmin = logf(ov_rmin[k] * 0.6f);
        target = clampf(target, lmin, lmax);
        float tau_c = (target < s->ldr_lr[k]) ? OV_LDR_ON_S * ov_cell_up[k] : OV_LDR_OFF_S * ov_cell_dn[k];
        float ac = 1.0f - expf(-1.0f / (tau_c * fsc));
        s->ldr_lr[k] = flush_dn(s->ldr_lr[k] + ac * (target - s->ldr_lr[k]));
        float R0 = expf(s->ldr_lr[k]) + OV_R6;

        /* stage corner including the 1 uF block capacitor */
        float Cp = ov_cp[k];
        float w0 = (OV_CDC + Cp) / (R0 * Cp * OV_CDC);
        float fc = w0 / (2.0f * (float)EP_PI);
        if (fc < 0.05f) fc = 0.05f;
        if (fc > 0.45f * fs) fc = 0.45f * fs;
        float p = 1.0f / tanf((float)EP_PI * fc / fs);
        float kc = Cp / (Cp + OV_CDC);
        float ke = OV_CDC / (Cp + OV_CDC);
        float A = ov_alpha[k] * ke - ov_beta[k] * kc;
        float bp = ov_beta[k] * p;
        s->b0[k] = (A - bp) / (1.0f + p);
        s->b1[k] = (A + bp) / (1.0f + p);
        s->a1[k] = (1.0f - p) / (1.0f + p);
        acc += clampf(L / Lref, 0.0f, 1.0f);
    }
    s->lfo_now = 0.25f * acc;
}

static void ov_process(void *st, const float *in, float *out, uint32_t n, const ep_controls_t *c)
{
    ov_t *s = st;
    const float fs = (float)EP_SAMPLE_RATE;
    if (s->speed_s < 0.0f) { s->speed_s = c->pot[0]; s->int_s = c->pot[1]; s->mix_s = c->pot[2]; }

    const float lm_a  = 1.0f - expf(-2.0f * (float)EP_PI * 380.0f / fs);
    const float top_a = 1.0f - expf(-2.0f * (float)EP_PI * 6800.0f / fs);
    const float dc_r  = 1.0f - 2.0f * (float)EP_PI * 12.0f / fs;
    const float trim = 0.5f + 0.625f * ((float)s->volume / 100.0f);
    const float pb = tanhf(OV_PRE_ASYM);
    const float pre_norm = 1.0f / (OV_PRE_DRIVE * (1.0f - pb * pb));
    const float sb = tanhf(OV_STAGE_ASYM);
    const float st_norm = 1.0f / (OV_STAGE_DRIVE * (1.0f - sb * sb));

    for (uint32_t i = 0; i < n; i++) {
        s->speed_s += 0.004f * (c->pot[0] - s->speed_s);
        s->int_s   += 0.004f * (c->pot[1] - s->int_s);
        s->mix_s   += 0.004f * (c->pot[2] - s->mix_s);

        if (s->ctrl_ctr == 0) ov_update_control(s, fs);
        s->ctrl_ctr = (s->ctrl_ctr + 1) % OV_CTRL_DECIM;

        /* warm preamp before the dry/wet split */
        float x = safe(in[i]);
        s->lm_lp = flush_dn(s->lm_lp + lm_a * (x - s->lm_lp));
        float pre = x + OV_LM_BOOST * s->lm_lp;
        float dry = (tanhf(OV_PRE_DRIVE * pre + OV_PRE_ASYM) - pb) * pre_norm;

        float v = dry;
        for (int k = 0; k < 4; k++) {
            /* gentle asymmetric Darlington clipping at the stage input */
            v = (tanhf(OV_STAGE_DRIVE * v + OV_STAGE_ASYM) - sb) * st_norm;
            float y = s->b0[k] * v + s->b1[k] * s->x1[k] - s->a1[k] * s->y1[k];
            s->x1[k] = flush_dn(v);
            s->y1[k] = flush_dn(y);
            v = y;
        }
        float wet = v;

        float m = clampf(s->mix_s, 0.0f, 1.0f);
        float chorus = 0.5f * (dry + OV_WET_BAL * wet);
        float y = (1.0f - m) * chorus + m * wet * 0.80f;
        /* Chorus low-band throb tame: the raw 4-stage chorus swung the 70-250 Hz band
         * ~17 dB (choppy). Pull the low part of the chorus modulation (chorus - dry)
         * partly back toward dry; the kept fraction grows with Intensity^1.6, so the
         * default Intensity (85 %) gives a chewy ~10 dB throb and 100 % a deeper ~14 dB.
         * Vibrato (wet only) is untouched. */
        {
            float inten = clampf(s->int_s, 0.0f, 1.0f);
            float kl = OV_LOW_KEEP * powf(inten, 1.6f);
            float md = chorus - dry;
            const float ma = 1.0f - expf(-2.0f * (float)EP_PI * OV_LOW_FC / fs);
            s->mod_lp = flush_dn(s->mod_lp + ma * (md - s->mod_lp));
            y -= (1.0f - m) * (1.0f - kl) * s->mod_lp;
        }
        y *= OV_MAKEUP;

        /* vintage top rolloff */
        s->top_lp = flush_dn(s->top_lp + top_a * (y - s->top_lp));
        y = s->top_lp;

        /* DC blocker */
        float dco = y - s->dc_x + dc_r * s->dc_y;
        s->dc_x = y;
        s->dc_y = flush_dn(dco);
        y = dco * trim;

        out[i] = safe(y);
    }
}

static void ov_leds(void *st, ep_led_rgb_t leds[EP_NUM_LEDS])
{
    ov_t *s = st;
    float p = s->lfo_now * (float)EP_NUM_LEDS;
    for (int i = 0; i < EP_NUM_LEDS; i++) {
        float f = 1.0f - fabsf(p - (float)i); if (f < 0) f = 0;
        leds[i] = (ep_led_rgb_t){ (uint8_t)(255 * f), (uint8_t)(90 * f), 0 };
    }
}

static void ov_status(void *st, ep_status_t *o)
{
    ov_t *s = st;
    memset(o, 0, sizeof(*o));
    snprintf(o->text, sizeof(o->text), "%.2f Hz | %s | Lamp %d", ov_speed_hz(s->speed_s),
             s->mix_s > 0.5f ? "Vibrato" : "Chorus", s->lamp_bias);
}

static void ov_fmt_pot(void *st, int pot, float v, char *buf, size_t len)
{
    (void)st;
    if (pot == 0) snprintf(buf, len, "%.2f Hz", ov_speed_hz(v));
    else if (pot == 1) snprintf(buf, len, "%.0f %%", 100.0f * v);
    else snprintf(buf, len, "%s %.0f %%", v > 0.5f ? "Vib" : "Cho", 100.0f * v);
}

static int32_t ov_get_param(void *st, int idx) { ov_t *s = st; return idx == 0 ? s->lamp_bias : s->volume; }
static void ov_set_param(void *st, int idx, int32_t v)
{
    ov_t *s = st;
    int c = v < 0 ? 0 : v > 100 ? 100 : (int)v;
    if (idx == 0) s->lamp_bias = c; else if (idx == 1) s->volume = c;
}

static const ep_param_desc_t ov_params[] = {
    { "Lamp",   EP_PARAM_RANGE, 0, 100, 70, NULL, 0 },
    { "Volume", EP_PARAM_RANGE, 0, 100, 80, NULL, 0 },
};

const ep_effect_t ep_effect_descriptor = {
    .magic = EP_EFFECT_MAGIC,
    .sdk_version = EP_SDK_VERSION,
    .id = "org.2bitornot2bit.optical_vibe",
    .name = "Optical Vibe",
    .author = "2bitOrNot2Bit",
    .version = "2.0.0",
    .category = "Modulation",
    .pot_names = { "Speed", "Intensity", "Cho/Vib" },
    .pot_fmt = { EP_POT_FMT_HZ, EP_POT_FMT_PERCENT, EP_POT_FMT_CUSTOM },
    .fs_left_label = "-",
    .fs_right_label = "-",
    .params = ov_params,
    .param_count = 2,
    .init = ov_init,
    .deinit = ov_deinit,
    .process_block = ov_process,
    .on_footswitch = NULL,
    .update_leds = ov_leds,
    .get_status_text = ov_status,
    .format_pot = ov_fmt_pot,
    .get_param = ov_get_param,
    .set_param = ov_set_param,
};
