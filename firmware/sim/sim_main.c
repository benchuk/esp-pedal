/**
 * @file sim_main.c
 * @brief esp-pedal desktop simulator / offline test harness (macOS + Linux).
 *
 * Loads the three SDK effects (statically, by including their sources with a
 * renamed descriptor symbol), runs them on a synthesized plucked-guitar signal,
 * injects simulated footswitch events, measures CPU time per 64-sample block,
 * checks for NaN/Inf/denormals, writes WAV files and CSV traces for plotting.
 *
 * Build:  make            (see Makefile)
 * Run:    ./sim_main      (writes to ./out/)
 *
 * A live CoreAudio / GUI version is described in mac_realtime_readme.md.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <stdint.h>
#include <float.h>
#include "../sdk/esp_pedal_sdk.h"

/* ---- link the three effects into one binary ---- */
#define ep_effect_descriptor od_descriptor
#include "../effects/fx_overdrive.c"
#undef ep_effect_descriptor
#define ep_effect_descriptor dl_descriptor
#include "../effects/fx_delay.c"
#undef ep_effect_descriptor
#define ep_effect_descriptor tn_descriptor
#include "../effects/fx_tuner.c"
#undef ep_effect_descriptor

#define FS_HZ   48000
#define BLOCK   64
#define OUTDIR  "out"

/* ------------------------------------------------------------ host services */
static size_t g_bytes_internal = 0, g_bytes_psram = 0;
static void *host_alloc(size_t n, ep_mem_kind_t kind)
{
    void *p = calloc(1, n);
    if (p) { if (kind == EP_ALLOC_PSRAM) g_bytes_psram += n; else g_bytes_internal += n; }
    return p;
}
static void host_release(void *p) { free(p); }
static void host_log(const char *m) { fprintf(stderr, "[effect] %s\n", m); }
static ep_host_t g_host = { EP_SDK_VERSION, EP_SAMPLE_RATE, BLOCK, host_alloc, host_release, host_log };

/* ------------------------------------------------------------ WAV writer */
static void write_wav(const char *path, const float *x, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    uint32_t data_bytes = (uint32_t)(n * 2), sr = FS_HZ, byte_rate = FS_HZ * 2, riff = 36 + data_bytes;
    uint16_t fmt = 1, ch = 1, align = 2, bits = 16, sz16 = 16;
    uint32_t sz16_32 = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f); fwrite(&sz16_32, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&byte_rate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data_bytes, 4, 1, f);
    (void)sz16;
    for (size_t i = 0; i < n; i++) {
        float v = x[i]; if (v > 1) v = 1; if (v < -1) v = -1;
        int16_t s = (int16_t)lrintf(v * 32767.0f);
        fwrite(&s, 2, 1, f);
    }
    fclose(f);
}

/* ------------------------------------------------- plucked guitar synthesis */
/* One pluck: harmonic series with 1/k^1.3 amplitudes, slight inharmonicity,
 * per-harmonic exponential decay (highs decay faster), 3 ms attack, plus a
 * short pick-noise transient. amp is peak target before normalization. */
static void add_pluck(float *x, size_t n, double t0, double f0, double amp, double decay_s, unsigned *seed)
{
    size_t start = (size_t)(t0 * FS_HZ);
    const int H = 24;
    double ph[H + 1], fh[H + 1], ah[H + 1], dk[H + 1];
    for (int k = 1; k <= H; k++) {
        fh[k] = f0 * k * sqrt(1.0 + 0.00008 * k * k);
        if (fh[k] > 0.45 * FS_HZ) { ah[k] = 0; continue; }
        ah[k] = 1.0 / pow((double)k, 1.3);
        dk[k] = exp(-1.0 / (decay_s / (1.0 + 0.35 * (k - 1)) * FS_HZ));
        *seed = *seed * 1664525u + 1013904223u;
        ph[k] = (*seed >> 8) / 16777216.0 * 2.0 * EP_PI;
    }
    double env[H + 1];
    for (int k = 1; k <= H; k++) env[k] = ah[k];
    for (size_t i = start; i < n; i++) {
        double t = (double)(i - start) / FS_HZ;
        double att = t < 0.003 ? t / 0.003 : 1.0;
        double s = 0;
        for (int k = 1; k <= H; k++) {
            if (ah[k] == 0) continue;
            s += env[k] * sin(2.0 * EP_PI * fh[k] * t + ph[k]);
            env[k] *= dk[k];
        }
        double noise = 0;
        if (t < 0.004) {
            *seed = *seed * 1664525u + 1013904223u;
            noise = (((*seed >> 8) / 8388608.0) - 1.0) * 0.25 * (1.0 - t / 0.004);
        }
        x[i] += (float)(amp * (att * s * 0.35 + noise));
        if (t > 8.0 * decay_s) break;
    }
}

static void normalize_peak(float *x, size_t n, float peak)
{
    float m = 0;
    for (size_t i = 0; i < n; i++) { float a = fabsf(x[i]); if (a > m) m = a; }
    if (m > 0) for (size_t i = 0; i < n; i++) x[i] *= peak / m;
}

/* ------------------------------------------------------------ utilities */
static double now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
}

typedef struct {
    long blocks, nan, inf, denorm, subnormal_in;
    double total_us, max_us;
    double *per_block;
    float peak_out;
} stats_t;

static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

static void check_sample(stats_t *st, float v)
{
    if (isnan(v)) st->nan++;
    else if (isinf(v)) st->inf++;
    else if (fpclassify(v) == FP_SUBNORMAL) st->denorm++;
    float a = fabsf(v); if (a > st->peak_out) st->peak_out = a;
}

/* Footswitch script */
typedef struct { double t; ep_fs_id_t fs; ep_fs_event_t ev; const char *label; } fs_script_t;

typedef struct {
    const char *name;
    const ep_effect_t *fx;
    float pot[3];
} run_cfg_t;

/* LED trace: one row per LED update */
static void leds_csv_row(FILE *f, double t, const ep_led_rgb_t l[8])
{
    fprintf(f, "%.4f", t);
    for (int i = 0; i < 8; i++) fprintf(f, ",%d,%d,%d", l[i].r, l[i].g, l[i].b);
    fprintf(f, "\n");
}

static stats_t run_effect(const run_cfg_t *cfg, const float *in, float *out, size_t n,
                          const fs_script_t *script, int n_script,
                          FILE *trace, FILE *ledcsv, void (*trace_fn)(FILE *, double, void *, const ep_controls_t *))
{
    stats_t st; memset(&st, 0, sizeof st);
    size_t nb = (n + BLOCK - 1) / BLOCK;
    st.per_block = calloc(nb, sizeof(double));
    void *state = cfg->fx->init(&g_host);
    if (!state) { fprintf(stderr, "init failed for %s\n", cfg->name); exit(1); }
    ep_controls_t ctl = { { cfg->pot[0], cfg->pot[1], cfg->pot[2] }, 0, false };
    int si = 0;
    const int led_period_blocks = 15; /* 64*15 = 960 samples = 20 ms -> 50 Hz */
    float bin[BLOCK], bout[BLOCK];
    for (size_t b = 0; b < nb; b++) {
        size_t off = b * BLOCK;
        uint32_t cnt = (uint32_t)((n - off) < BLOCK ? (n - off) : BLOCK);
        memset(bin, 0, sizeof bin);
        memcpy(bin, in + off, cnt * sizeof(float));
        double t = (double)off / FS_HZ;
        while (si < n_script && script[si].t <= t + 1e-9) {
            cfg->fx->on_footswitch(state, script[si].fs, script[si].ev);
            si++;
        }
        ctl.block_index = (uint32_t)b;
        double t0 = now_us();
        cfg->fx->process_block(state, bin, bout, BLOCK, &ctl);
        double dt = now_us() - t0;
        st.per_block[b] = dt; st.total_us += dt; if (dt > st.max_us) st.max_us = dt; st.blocks++;
        for (uint32_t i = 0; i < cnt; i++) { out[off + i] = bout[i]; check_sample(&st, bout[i]); }
        if (b % led_period_blocks == 0) {
            ep_led_rgb_t leds[8];
            cfg->fx->update_leds(state, leds);
            if (ledcsv) leds_csv_row(ledcsv, t, leds);
            if (trace && trace_fn) trace_fn(trace, t, state, &ctl);
        }
    }
    cfg->fx->deinit(state);
    return st;
}

/* trace callbacks need access to effect internals only through the public status API.
 * Effects are included above so their state types are visible; use public get_status. */
static const ep_effect_t *g_trace_fx;
static void trace_status(FILE *f, double t, void *state, const ep_controls_t *c)
{
    ep_status_t s; memset(&s, 0, sizeof s);
    if (g_trace_fx->get_status_text) g_trace_fx->get_status_text(state, &s);
    fprintf(f, "%.4f,%.3f,%.3f,%.3f,%s,%.3f,%.4f,%.3f,%s\n", t, c->pot[0], c->pot[1], c->pot[2],
            s.note, s.cents, s.frequency_hz, s.bpm, s.text);
}

static void print_stats(const char *name, stats_t *st)
{
    double *sorted = malloc(st->blocks * sizeof(double));
    memcpy(sorted, st->per_block, st->blocks * sizeof(double));
    qsort(sorted, st->blocks, sizeof(double), cmp_d);
    double p99 = sorted[(size_t)(st->blocks * 0.99)];
    double med = sorted[st->blocks / 2];
    const double budget = 1e6 * BLOCK / FS_HZ;
    printf("%-22s blocks=%4ld  avg=%7.2f us  median=%7.2f us  p99=%7.2f us  max=%7.2f us  "
           "(budget %.0f us -> avg %.2f%%)  NaN=%ld Inf=%ld denormal_out=%ld peak_out=%.3f\n",
           name, st->blocks, st->total_us / st->blocks, med, p99, st->max_us, budget,
           100.0 * (st->total_us / st->blocks) / budget, st->nan, st->inf, st->denorm, st->peak_out);
    free(sorted);
}

static void write_csv_signals(const char *path, const float *a, const float *b, size_t n)
{
    FILE *f = fopen(path, "w");
    fprintf(f, "t,dry,wet\n");
    for (size_t i = 0; i < n; i++) fprintf(f, "%.6f,%.6f,%.6f\n", (double)i / FS_HZ, a[i], b[i]);
    fclose(f);
}

int main(void)
{
    system("mkdir -p " OUTDIR);
    unsigned seed = 12345;
    printf("esp-pedal simulator  |  SDK v%d.%d  |  %d Hz, block %d (%.3f ms budget)\n",
           EP_SDK_VERSION_MAJOR, EP_SDK_VERSION_MINOR, FS_HZ, BLOCK, 1000.0 * BLOCK / FS_HZ);

    /* ======================= 1. OVERDRIVE ======================= */
    {
        size_t n = (size_t)(3.0 * FS_HZ);
        float *in = calloc(n, sizeof(float)), *out = calloc(n, sizeof(float));
        /* plucked open-position chord tones: E2, A2, E4 (staggered like a strum) */
        add_pluck(in, n, 0.05, 82.41, 1.0, 1.2, &seed);
        add_pluck(in, n, 0.08, 110.00, 0.9, 1.1, &seed);
        add_pluck(in, n, 0.11, 329.63, 0.7, 0.8, &seed);
        add_pluck(in, n, 1.60, 82.41, 1.0, 1.0, &seed);
        add_pluck(in, n, 1.63, 110.00, 0.9, 1.0, &seed);
        add_pluck(in, n, 1.66, 329.63, 0.7, 0.7, &seed);
        normalize_peak(in, n, 0.35f); /* ~ typical guitar level at the ADC (~1 Vpp) */

        run_cfg_t cfg = { "overdrive", &od_descriptor, { 0.55f, 0.55f, 0.80f } };
        fs_script_t scr[] = {
            { 1.60, EP_FS_LEFT, EP_FS_SHORT_PRESS, "Boost ON" },
            { 2.60, EP_FS_RIGHT, EP_FS_SHORT_PRESS, "Bright ON" },
        };
        FILE *led = fopen(OUTDIR "/overdrive_leds.csv", "w");
        FILE *tr = fopen(OUTDIR "/overdrive_status.csv", "w");
        fprintf(led, "t,r0,g0,b0,r1,g1,b1,r2,g2,b2,r3,g3,b3,r4,g4,b4,r5,g5,b5,r6,g6,b6,r7,g7,b7\n");
        g_trace_fx = &od_descriptor;
        g_bytes_internal = g_bytes_psram = 0;
        stats_t st = run_effect(&cfg, in, out, n, scr, 2, tr, led, trace_status);
        fclose(led); fclose(tr);
        print_stats("overdrive", &st);
        printf("    memory: internal=%zu B  psram=%zu B\n", g_bytes_internal, g_bytes_psram);
        write_wav(OUTDIR "/overdrive_dry.wav", in, n);
        write_wav(OUTDIR "/overdrive_wet.wav", out, n);
        write_csv_signals(OUTDIR "/overdrive.csv", in, out, n);

        /* clipping amount: compare crest factor (peak/RMS) */
        double rd = 0, rw = 0; float pd = 0, pw = 0;
        for (size_t i = 0; i < n; i++) { rd += in[i] * in[i]; rw += out[i] * out[i]; if (fabsf(in[i]) > pd) pd = fabsf(in[i]); if (fabsf(out[i]) > pw) pw = fabsf(out[i]); }
        rd = sqrt(rd / n); rw = sqrt(rw / n);
        printf("    dry RMS %.4f crest %.2f | wet RMS %.4f crest %.2f (lower crest = more compressed/clipped)\n",
               rd, pd / rd, rw, pw / rw);

        /* transfer curve of the static clipper (same math as the effect) */
        FILE *tc = fopen(OUTDIR "/overdrive_transfer.csv", "w");
        fprintf(tc, "x,clean,drive,boost\n");
        float g1 = 1.0f + 49.0f * 0.55f * 0.55f;
        for (int i = 0; i <= 400; i++) {
            float x = -1.0f + 2.0f * i / 400.0f;
            const float bias = 0.15f;
            float c1 = tanhf(g1 * x + bias) - tanhf(bias);
            float c2 = tanhf(3.0f * g1 * x + bias) - tanhf(bias);
            fprintf(tc, "%.4f,%.4f,%.4f,%.4f\n", x, x, c1, c2);
        }
        fclose(tc);
        free(in); free(out); free(st.per_block);
    }

    /* ======================= 2. DELAY + TAP TEMPO ======================= */
    {
        size_t n = (size_t)(4.5 * FS_HZ);
        float *in = calloc(n, sizeof(float)), *out = calloc(n, sizeof(float));
        /* short muted-ish plucks so the echoes are easy to see */
        add_pluck(in, n, 0.05, 110.00, 1.0, 0.18, &seed);
        add_pluck(in, n, 0.35, 164.81, 0.8, 0.18, &seed);
        add_pluck(in, n, 2.30, 146.83, 1.0, 0.18, &seed);
        normalize_peak(in, n, 0.5f);

        run_cfg_t cfg = { "delay", &dl_descriptor, { 0.50f, 0.55f, 0.45f } };
        /* tap tempo: taps at 1.00, 1.50, 2.00, 2.50 s -> 500 ms -> 120 BPM.
         * freeze ON at 3.2 s, OFF at 4.1 s */
        fs_script_t scr[] = {
            { 1.00, EP_FS_RIGHT, EP_FS_SHORT_PRESS, "tap 1" },
            { 1.50, EP_FS_RIGHT, EP_FS_SHORT_PRESS, "tap 2" },
            { 2.00, EP_FS_RIGHT, EP_FS_SHORT_PRESS, "tap 3" },
            { 2.50, EP_FS_RIGHT, EP_FS_SHORT_PRESS, "tap 4" },
            { 3.20, EP_FS_LEFT,  EP_FS_SHORT_PRESS, "freeze on" },
            { 4.10, EP_FS_LEFT,  EP_FS_SHORT_PRESS, "freeze off" },
        };
        FILE *led = fopen(OUTDIR "/delay_leds.csv", "w");
        FILE *tr = fopen(OUTDIR "/delay_status.csv", "w");
        fprintf(led, "t,r0,g0,b0,r1,g1,b1,r2,g2,b2,r3,g3,b3,r4,g4,b4,r5,g5,b5,r6,g6,b6,r7,g7,b7\n");
        g_trace_fx = &dl_descriptor;
        g_bytes_internal = g_bytes_psram = 0;
        stats_t st = run_effect(&cfg, in, out, n, scr, 6, tr, led, trace_status);
        fclose(led); fclose(tr);
        print_stats("delay", &st);
        printf("    memory: internal=%zu B  psram=%zu B (2.0 s delay line)\n", g_bytes_internal, g_bytes_psram);
        write_wav(OUTDIR "/delay_dry.wav", in, n);
        write_wav(OUTDIR "/delay_wet.wav", out, n);
        write_csv_signals(OUTDIR "/delay.csv", in, out, n);

        /* echo timing check: find peaks of the wet envelope after the 2.30 s pluck */
        free(in); free(out); free(st.per_block);
    }

    /* ======================= 3. TUNER ======================= */
    {
        /* sequence: A2 = 110 Hz in tune; A2 +30 cents (sharp); A2 -20 cents (flat);
         * E2 = 82.41 Hz; E4 = 329.63 Hz; then silence */
        struct { double t0, t1, f; const char *lbl; } seg[] = {
            { 0.05, 1.00, 110.000, "A2 in tune" },
            { 1.10, 1.90, 110.000 * 1.01748, "A2 +30 cents" },
            { 2.00, 2.80, 110.000 * 0.98851, "A2 -20 cents" },
            { 2.90, 3.70, 82.407,  "E2" },
            { 3.80, 4.60, 329.628, "E4" },
        };
        size_t n = (size_t)(5.0 * FS_HZ);
        float *in = calloc(n, sizeof(float)), *out = calloc(n, sizeof(float));
        /* render each note separately, fade it out 40 ms before its segment ends,
         * and add it, so the notes never overlap */
        float *tmp = calloc(n, sizeof(float));
        for (int k = 0; k < 5; k++) {
            memset(tmp, 0, n * sizeof(float));
            add_pluck(tmp, n, seg[k].t0, seg[k].f, 1.0, 1.5, &seed);
            size_t end = (size_t)(seg[k].t1 * FS_HZ), fade = (size_t)(0.04 * FS_HZ);
            for (size_t i = end - fade; i < end; i++) tmp[i] *= (float)(end - i) / (float)fade;
            for (size_t i = end; i < n; i++) tmp[i] = 0.0f;
            for (size_t i = 0; i < n; i++) in[i] += tmp[i];
        }
        free(tmp);
        normalize_peak(in, n, 0.4f);

        run_cfg_t cfg = { "tuner", &tn_descriptor, { 0.0f, 0.5f, 1.0f } }; /* muted output, A4=440, full brightness */
        FILE *led = fopen(OUTDIR "/tuner_leds.csv", "w");
        FILE *tr = fopen(OUTDIR "/tuner_status.csv", "w");
        fprintf(led, "t,r0,g0,b0,r1,g1,b1,r2,g2,b2,r3,g3,b3,r4,g4,b4,r5,g5,b5,r6,g6,b6,r7,g7,b7\n");
        g_trace_fx = &tn_descriptor;
        g_bytes_internal = g_bytes_psram = 0;
        stats_t st = run_effect(&cfg, in, out, n, NULL, 0, tr, led, trace_status);
        fclose(led); fclose(tr);
        print_stats("tuner", &st);
        printf("    memory: internal=%zu B  psram=%zu B\n", g_bytes_internal, g_bytes_psram);
        write_wav(OUTDIR "/tuner_input.wav", in, n);
        write_wav(OUTDIR "/tuner_output_muted.wav", out, n);
        free(in); free(out); free(st.per_block);
    }
    printf("outputs written to ./" OUTDIR "/\n");
    return 0;
}
