/**
 * @file sim_main.c
 * @brief Native Desktop Simulator for esp-pedal (Pure C11 + SDL2 + CMake).
 *
 * True 1:1 physical millimeter proportions:
 *   - Scale: 640 px / 84.0 mm = 7.61905 px/mm
 *   - Enclosure chassis: 148.0 x 106.0 mm  -> 1128 x 808 px
 *   - 3.49" AXS15231B bar LCD: 84.0 x 22.6 mm -> 640 x 172 px (exact 1:1 native!)
 *   - 24-segment slim RGB LED meter bar: 84.0 x 3.15 mm -> 640 x 24 px, 11 px above the LCD bezel
 *   - Physical LED MODE button (slim 7.6 x 3.7 mm) right of LED bar, clear of the bezel
 *   - 3 EC11 endless rotary encoders (with push) directly below LCD (static 1 2 3 only on chassis)
 *   - 3 metallic stompbox footswitches along the bottom row
 *
 * Links directly against the portable C11 DSP engine (fx_*.c + dsp_meters.c).
 * Builds cleanly on macOS (Apple Silicon / Intel) and Linux.
 *
 * License: MIT
 */
#include <SDL.h>
#include <zlib.h>

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <stdatomic.h>

#include "ep_gfx.h"
#include "ep_lcd_apps.h"
#include "ep_sim_api.h"
#include "wav_loader.h"

/* ---------- True 1:1 Physical Geometry (7.61905 px/mm) ----------
 * 3.49" panoramic Bar IPS touch LCD (AXS15231B, 640x172) active area 84.0 mm
 *   -> 640 px / 84.0 mm = 7.61905 px/mm, so the LCD is 1:1 in pixels AND mm.
 */
#define PX_PER_MM  (640.0f / 84.0f)

#define WIN_W      1168
static const char *sample_label(const char *file);
#define WIN_H      896

#define PEDAL_X    20
#define PEDAL_Y    20
#define PEDAL_W    1128  /* 148.0 mm */
#define PEDAL_H    808   /* 106.0 mm */
#define PEDAL_CX   (PEDAL_X + PEDAL_W / 2) /* 584 */

/* 3.49" panoramic black glass bezel (96.0 x 30.0 mm -> 732 x 228 px) */
#define BEZEL_W    732
#define BEZEL_H    228
#define BEZEL_X    (PEDAL_CX - BEZEL_W / 2) /* 218 */
#define BEZEL_Y    (PEDAL_Y + 136)

/* Active 640x172 LCD (84.0 x 22.6 mm -> exact 1:1 native 640x172 px!) */
#define LCD_X      (PEDAL_CX - EP_LCD_W / 2) /* 264 */
#define LCD_Y      (BEZEL_Y + (BEZEL_H - EP_LCD_H) / 2)

/* 24-segment slim RGB LED meter bar (MPC-style): 84.0 x 3.15 mm diffuser channel
 * -> 640 x 24 px, exactly the active LCD width, sitting 11 px above the bezel top. */
#define LED_W      640
#define LED_H      24
#define LED_X      LCD_X
#define LED_GAP    11                 /* clear gap: channel bottom -> bezel top */
#define LED_Y      (BEZEL_Y - LED_GAP - LED_H)
#define LED_SEGS   EP_LED_BAR_SEGMENTS
#define LED_SEG_W  19
#define LED_SEG_H  16

/* Physical orange LED MODE tactile button, slim (58 x 28 px = 7.6 x 3.7 mm),
 * right of the LED bar, vertically centred on it. Its drop shadow ends
 * >= 12 px above the bezel top. */
#define BTN_LED_W  58
#define BTN_LED_H  28
#define BTN_LED_X  (LED_X + LED_W + 18)
#define BTN_LED_Y  (LED_Y - 7)   /* bottom incl. shadow 12 px above bezel top */
#define BTN_LED_SHADOW 2

/* 3 Physical EC11 endless rotary encoders (~15 mm dia) aligned 1-to-1 beneath the
 * 3 x 213 px columns of the LCD's OS/SDK bottom pot bar. */
#define KNOB_Y     (PEDAL_Y + 486)
#define KNOB_R     57
static const int KNOB_X[3] = {
    LCD_X + 106,  /* 370: column 0 center */
    LCD_X + 320,  /* 584: column 1 center */
    LCD_X + 533,  /* 797: column 2 center */
};

/* 3 Stompbox Footswitches (bottom row) */
#define FS_Y       (PEDAL_Y + 694)
#define FS_R       42
static const int FS_X[3] = { PEDAL_CX - 330, PEDAL_CX, PEDAL_CX + 330 };

/* Bottom Dark Transport Bar (56 px, scale=2 readable buttons) */
#define BAR_H      56
#define BAR_Y      (WIN_H - BAR_H)

typedef struct { int x, y, w, h; } rect_i_t;

static const rect_i_t R_PLAY   = {  14, BAR_Y + 10, 108, 36 };
static const rect_i_t R_LOOP   = { 130, BAR_Y + 10,  76, 36 };
static const rect_i_t R_SPREV  = { 216, BAR_Y + 10,  36, 36 };
static const rect_i_t R_SNEXT  = { 448, BAR_Y + 10,  36, 36 };
static const rect_i_t R_ZOOM   = { 496, BAR_Y + 10, 134, 36 };
static const rect_i_t R_FULL   = { 638, BAR_Y + 10,  96, 36 };
static const rect_i_t R_SHOT   = { 742, BAR_Y + 10,  80, 36 };
static const rect_i_t R_VOICE  = { 830, BAR_Y + 10, 104, 36 };
static const rect_i_t R_LIVE   = { 942, BAR_Y + 10,  96, 36 };   /* LIVE IN toggle (M / I) */

typedef enum {
    ZOOM_FIT = 0,
    ZOOM_1_1_MM,
    ZOOM_100,
    ZOOM_125,
    ZOOM_150,
    ZOOM_COUNT
} zoom_mode_t;

static const char *zoom_mode_label(zoom_mode_t m)
{
    switch (m) {
        case ZOOM_FIT:    return "ZOOM:FIT";
        case ZOOM_1_1_MM: return "1:1 MM";
        case ZOOM_100:    return "100%";
        case ZOOM_125:    return "125%";
        case ZOOM_150:    return "150%";
        default:          return "ZOOM";
    }
}

static const float DEFAULT_POTS[EP_SIM_NUM_EFFECTS][3] = {
    { 0.55f, 0.50f, 0.80f },
    { 0.60f, 0.50f, 0.75f },
    { 0.65f, 0.70f, 0.75f },
    { 0.45f, 0.45f, 0.40f },
    { 0.35f, 0.80f, 0.85f },
    { 0.588f, 0.85f, 0.00f },
    { 0.62f, 0.72f, 0.45f },
    { 0.60f, 0.55f, 0.78f },
    { 0.55f, 0.52f, 0.80f },
    { 0.35f, 0.65f, 0.65f },
    { 0.48f, 0.45f, 0.75f },
    { 0.50f, 0.75f, 0.70f },
    { 0.45f, 0.65f, 0.55f },
    { 0.62f, 0.35f, 0.50f },
    { 0.38f, 0.78f, 0.55f },
    { 0.45f, 0.65f, 0.30f },
    { 0.50f, 0.60f, 0.35f },
};

/* ---------- LIVE IN: Mac guitar / microphone live audio input ----------
 * SDL2 capture device (48 kHz mono float32, 256-sample buffers) -> lock-free
 * SPSC ring buffer -> output callback -> gentle -60 dB noise gate + soft
 * limiter -> ep_sim_process_input() -> DSP chain -> output device. */
#define LIVE_MAX_DEV    16
#define LIVE_RING_SIZE  8192u          /* power of two, samples */
#define LIVE_RING_MASK  (LIVE_RING_SIZE - 1u)
#define LIVE_TARGET     384            /* ring fill target (~8 ms) */
#define LIVE_MAX_FILL   1536           /* above this, drop oldest (latency guard) */

typedef struct {
    bool active;                       /* LIVE IN on and capture running */
    int  ndev;                         /* enumerated capture devices */
    int  cur;                          /* selected capture device */
    char names[LIVE_MAX_DEV][160];
    SDL_AudioDeviceID cap;
    int  cap_channels;
    /* ring (capture thread = producer, output thread = consumer) */
    float ring[LIVE_RING_SIZE];
    atomic_uint wr, rd;
    atomic_int  flush_req;
    /* output-thread DSP state */
    bool  primed;
    float gate_env, gate_gain;
    float in_level;                    /* smoothed live input peak for the UI */
} live_in_t;

static live_in_t g_live;

static void live_enumerate(void)
{
    g_live.ndev = 0;
    int n = SDL_GetNumAudioDevices(1);
    if (n < 0) n = 0;
    for (int i = 0; i < n && g_live.ndev < LIVE_MAX_DEV; i++) {
        const char *nm = SDL_GetAudioDeviceName(i, 1);
        snprintf(g_live.names[g_live.ndev], sizeof(g_live.names[0]), "%s", nm ? nm : "Input");
        g_live.ndev++;
    }
    if (g_live.cur >= g_live.ndev) g_live.cur = 0;
    fprintf(stderr, "esp-pedal sim: %d audio input device(s)\n", g_live.ndev);
    for (int i = 0; i < g_live.ndev; i++) fprintf(stderr, "  input %d: %s\n", i, g_live.names[i]);
}

static unsigned live_fill(void)
{
    unsigned w = atomic_load_explicit(&g_live.wr, memory_order_acquire);
    unsigned r = atomic_load_explicit(&g_live.rd, memory_order_acquire);
    return (w - r) & LIVE_RING_MASK;
}

static void live_capture_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    const float *in = (const float *)stream;
    int ch = g_live.cap_channels > 0 ? g_live.cap_channels : 1;
    int frames = len / (int)(sizeof(float) * (size_t)ch);
    unsigned w = atomic_load_explicit(&g_live.wr, memory_order_relaxed);
    unsigned r = atomic_load_explicit(&g_live.rd, memory_order_acquire);
    float pk = 0.0f;
    for (int i = 0; i < frames; i++) {
        float v = 0.0f;
        for (int c = 0; c < ch; c++) v += in[i * ch + c];
        v /= (float)ch;
        if (!isfinite(v)) v = 0.0f;
        if (fabsf(v) > pk) pk = fabsf(v);
        unsigned nw = (w + 1u) & LIVE_RING_MASK;
        if (nw == r) break;            /* full: drop the rest */
        g_live.ring[w] = v;
        w = nw;
    }
    atomic_store_explicit(&g_live.wr, w, memory_order_release);
    g_live.in_level = 0.8f * g_live.in_level + 0.2f * pk;
}

static bool live_open_device(int idx)
{
    if (g_live.ndev <= 0) return false;
    idx = ((idx % g_live.ndev) + g_live.ndev) % g_live.ndev;
    if (g_live.cap != 0) { SDL_CloseAudioDevice(g_live.cap); g_live.cap = 0; }
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = EP_SAMPLE_RATE;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 256;
    want.callback = live_capture_cb;
    /* allow the device to deliver stereo; the callback downmixes to mono */
    SDL_AudioDeviceID d = SDL_OpenAudioDevice(g_live.names[idx], 1, &want, &have, SDL_AUDIO_ALLOW_CHANNELS_CHANGE);
    if (d == 0) {
        fprintf(stderr, "LIVE IN: cannot open input '%s': %s\n", g_live.names[idx], SDL_GetError());
        return false;
    }
    g_live.cap = d;
    g_live.cap_channels = have.channels;
    g_live.cur = idx;
    atomic_store(&g_live.flush_req, 1);
    g_live.primed = false;
    SDL_PauseAudioDevice(d, 0);
    fprintf(stderr, "LIVE IN: capturing '%s' (%d Hz, %d ch, %d samples)\n", g_live.names[idx], have.freq, have.channels, have.samples);
    return true;
}

static void live_stop(void)
{
    if (g_live.cap != 0) {
        SDL_PauseAudioDevice(g_live.cap, 1);
        SDL_CloseAudioDevice(g_live.cap);
        g_live.cap = 0;
    }
    g_live.active = false;
    g_live.in_level = 0.0f;
}

/* Returns true if LIVE IN is now active. */
static bool live_toggle(char *msg, size_t msglen)
{
    if (g_live.active) {
        live_stop();
        snprintf(msg, msglen, "LIVE IN off: sample loop");
        return false;
    }
    live_enumerate();
    if (g_live.ndev <= 0) {
        snprintf(msg, msglen, "LIVE IN: no audio input found");
        return false;
    }
    if (!live_open_device(g_live.cur)) {
        snprintf(msg, msglen, "LIVE IN: cannot open input (mic permission?)");
        return false;
    }
    g_live.active = true;
    g_live.gate_env = 0.0f;
    g_live.gate_gain = 0.0f;
    snprintf(msg, msglen, "LIVE IN: %.40s", g_live.names[g_live.cur]);
    return true;
}

static void live_cycle_device(int dir, char *msg, size_t msglen)
{
    if (!g_live.active || g_live.ndev <= 0) return;
    int prev = g_live.cur;
    int nx = ((g_live.cur + dir) % g_live.ndev + g_live.ndev) % g_live.ndev;
    if (live_open_device(nx)) {
        snprintf(msg, msglen, "LIVE IN %d/%d: %.36s", g_live.cur + 1, g_live.ndev, g_live.names[g_live.cur]);
    } else if (live_open_device(prev)) {
        snprintf(msg, msglen, "LIVE IN: cannot open that input");
    } else {
        live_stop();
        snprintf(msg, msglen, "LIVE IN: input lost");
    }
}

/* Output thread: pull n mono samples from the ring (zeros on underrun). */
static void live_pull(float *dst, int n)
{
    if (atomic_exchange(&g_live.flush_req, 0)) {
        atomic_store_explicit(&g_live.rd, atomic_load_explicit(&g_live.wr, memory_order_acquire), memory_order_release);
        g_live.primed = false;
    }
    unsigned fill = live_fill();
    if (!g_live.primed) {
        if ((int)fill >= LIVE_TARGET) g_live.primed = true;
        else { memset(dst, 0, (size_t)n * sizeof(float)); return; }
    }
    if ((int)fill > LIVE_MAX_FILL) {   /* clock drift / stall: drop oldest, keep latency low */
        unsigned r = atomic_load_explicit(&g_live.rd, memory_order_relaxed);
        r = (r + (fill - (unsigned)LIVE_TARGET)) & LIVE_RING_MASK;
        atomic_store_explicit(&g_live.rd, r, memory_order_release);
        fill = live_fill();
    }
    unsigned r = atomic_load_explicit(&g_live.rd, memory_order_relaxed);
    int got = 0;
    for (; got < n && got < (int)fill; got++) {
        dst[got] = g_live.ring[r];
        r = (r + 1u) & LIVE_RING_MASK;
    }
    atomic_store_explicit(&g_live.rd, r, memory_order_release);
    if (got < n) {
        memset(dst + got, 0, (size_t)(n - got) * sizeof(float));
        g_live.primed = false;         /* underrun: re-prime */
    }
}

/* Gentle noise gate (-60 dBFS, soft knee down to -72 dBFS) + soft limiter. */
static void live_condition(float *x, int n)
{
    const float fs = (float)EP_SAMPLE_RATE;
    const float env_a  = 1.0f - expf(-1.0f / (0.005f * fs));
    const float open_a = 1.0f - expf(-1.0f / (0.002f * fs));
    const float close_a= 1.0f - expf(-1.0f / (0.080f * fs));
    const float thr_hi = 0.001f;        /* -60 dBFS: fully open above */
    const float thr_lo = 0.00025f;      /* -72 dBFS: closed below */
    for (int i = 0; i < n; i++) {
        float v = x[i];
        float a = fabsf(v);
        g_live.gate_env += (a > g_live.gate_env ? 0.5f : env_a) * (a - g_live.gate_env);
        float t = (g_live.gate_env - thr_lo) / (thr_hi - thr_lo);
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        float target = t * t * (3.0f - 2.0f * t);
        g_live.gate_gain += (target > g_live.gate_gain ? open_a : close_a) * (target - g_live.gate_gain);
        v *= g_live.gate_gain;
        /* soft limiter: linear below 0.8, tanh knee above, never exceeds 1.0 */
        float av = fabsf(v);
        if (av > 0.8f) {
            float y = 0.8f + 0.2f * tanhf((av - 0.8f) / 0.2f);
            v = v < 0.0f ? -y : y;
        }
        x[i] = v;
    }
}


/* ---------- Software Framebuffers ---------- */
static uint32_t g_win_buf[WIN_W * WIN_H];
static uint32_t g_lcd_buf[EP_LCD_W * EP_LCD_H];

/* ---------- Headless PNG Writer (zlib) ---------- */
static void write_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >>  8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static void write_png_chunk(FILE *f, const char type[4], const uint8_t *data, uint32_t len)
{
    uint8_t hdr[8];
    write_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    fwrite(hdr, 1, 8, f);
    if (len > 0) fwrite(data, 1, len, f);
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, (const Bytef *)type, 4);
    if (len > 0) crc = crc32(crc, data, len);
    uint8_t crc_b[4];
    write_be32(crc_b, (uint32_t)crc);
    fwrite(crc_b, 1, 4, f);
}

static bool save_png_argb8888(const char *path, const uint32_t *argb, int w, int h)
{
    size_t raw_len = (size_t)h * (size_t)(1 + w * 3);
    uint8_t *raw = (uint8_t *)malloc(raw_len);
    if (!raw) return false;
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + (size_t)y * (size_t)(1 + w * 3);
        row[0] = 0; /* filter: None */
        for (int x = 0; x < w; x++) {
            uint32_t px = argb[y * w + x];
            row[1 + x * 3 + 0] = (uint8_t)((px >> 16) & 0xFFu);
            row[1 + x * 3 + 1] = (uint8_t)((px >>  8) & 0xFFu);
            row[1 + x * 3 + 2] = (uint8_t)(px & 0xFFu);
        }
    }
    uLongf zlen = compressBound((uLong)raw_len);
    uint8_t *zbuf = (uint8_t *)malloc(zlen);
    if (!zbuf || compress2(zbuf, &zlen, raw, (uLong)raw_len, 6) != Z_OK) {
        free(raw);
        free(zbuf);
        return false;
    }
    free(raw);

    FILE *f = fopen(path, "wb");
    if (!f) { free(zbuf); return false; }
    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13];
    write_be32(ihdr + 0, (uint32_t)w);
    write_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    write_png_chunk(f, "IHDR", ihdr, 13);
    write_png_chunk(f, "IDAT", zbuf, (uint32_t)zlen);
    write_png_chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(zbuf);
    return true;
}

/* ---------- Hit Testing Helpers ---------- */
static bool pt_in_rect(int x, int y, rect_i_t r)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static bool pt_in_circle(int x, int y, int cx, int cy, int r)
{
    int dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

/* ---------- Chassis & Hardware Rendering ---------- */
static void draw_screw(ep_gfx_t *g, int cx, int cy)
{
    ep_gfx_fill_circle(g, (float)cx + 1.0f, (float)cy + 1.5f, 10.0f, 0x000000u, 55);
    ep_gfx_fill_circle(g, (float)cx, (float)cy, 9.5f, 0xA8A69Eu, 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, 9.5f, 1.4f, 0x6F6E68u, 255);
    ep_gfx_fill_circle(g, (float)cx, (float)cy, 4.2f, 0x565550u, 255);
    ep_gfx_line(g, (float)(cx - 3), (float)(cy - 2), (float)(cx + 3), (float)(cy + 2), 0x353532u, 220);
}

static inline float ep_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Endless EC11 rotary encoder cap.
 * angle is the encoder's OWN accumulated rotation (radians); it only changes
 * when the user turns this encoder, never when the effect or a parameter
 * changes. There is no end-stop scale and no absolute pointer, so the physical
 * control can never look "out of sync" with the value shown on the LCD bar. */
static void draw_encoder(ep_gfx_t *g, int cx, int cy, float angle, uint32_t cap_hex, uint32_t mark_hex,
                         int index, bool active, bool pressed)
{
    const int R = pressed ? KNOB_R - 2 : KNOB_R;   /* cap sinks a little while pushed */
    const int oy = pressed ? 2 : 0;
    cy += oy;

    /* soft drop shadow (smaller when pressed) */
    ep_gfx_fill_circle(g, (float)cx + (pressed ? 2.0f : 4.0f), (float)cy + (pressed ? 4.0f : 8.0f),
                       (float)R + 1.0f, 0x000000u, 65);
    /* dark encoder body / mounting ring (no scale ticks around it) */
    ep_gfx_fill_circle(g, (float)cx, (float)cy, (float)R, 0x2B2D31u, 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, (float)R, 2.0f, active ? 0xF05A28u : 0x1A1B1Eu, 255);

    /* knurled grip: radial grip ticks around the rim of the cap, rotating with angle */
    const float cap_r = (float)(R - 6);
    ep_gfx_fill_circle(g, (float)cx, (float)cy, cap_r, ep_rgb_scale(cap_hex, 0.80f), 255);
    const int TEETH = 24;
    for (int i = 0; i < TEETH; i++) {
        float a = angle + (float)i * (float)(2.0 * EP_PI / TEETH);
        float r0 = cap_r - 9.0f, r1 = cap_r - 1.5f;
        ep_gfx_thick_line(g,
                          (float)cx + cosf(a) * r0, (float)cy + sinf(a) * r0,
                          (float)cx + cosf(a) * r1, (float)cy + sinf(a) * r1,
                          2.6f, ep_rgb_scale(cap_hex, (i & 1) ? 0.62f : 1.08f), 255);
    }

    /* top face + subtle notch ring that spins with the cap */
    const float face_r = cap_r - 11.0f;
    ep_gfx_fill_circle(g, (float)cx, (float)cy, face_r, cap_hex, 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, face_r, 1.4f, ep_rgb_scale(cap_hex, 0.72f), 255);
    for (int i = 0; i < 12; i++) {
        float a = angle + (float)i * (float)(2.0 * EP_PI / 12.0);
        float rr = face_r - 4.0f;
        ep_gfx_fill_circle(g, (float)cx + cosf(a) * rr, (float)cy + sinf(a) * rr,
                           (i == 0) ? 2.6f : 1.3f, (i == 0) ? mark_hex : ep_rgb_scale(cap_hex, 0.70f), 255);
    }

    /* subtle centre press indicator (the EC11 push switch) */
    ep_gfx_fill_circle(g, (float)cx, (float)cy, 11.0f, ep_rgb_scale(cap_hex, pressed ? 0.70f : 0.92f), 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, 11.0f, 1.6f, ep_rgb_scale(cap_hex, 0.55f), 255);
    ep_gfx_fill_circle(g, (float)cx, (float)cy, 4.0f, pressed ? 0xF05A28u : ep_rgb_scale(cap_hex, 0.62f), 255);

    /* Static chassis numeral ONLY ("1", "2", "3") - NO dynamic text on chassis! */
    char num[16];
    snprintf(num, sizeof(num), "%d", index + 1);
    ep_gfx_text_center(g, cx, cy - oy + KNOB_R + 20, num, 0x3D3C38u, 2);
}

static void draw_footswitch(ep_gfx_t *g, int cx, int cy, const char *label, bool pressed)
{
    ep_gfx_fill_circle(g, (float)cx + 3.0f, (float)cy + 7.0f, 58.0f, 0x000000u, 70);
    ep_gfx_fill_circle(g, (float)cx, (float)cy, 57.0f, 0xB8B9BCu, 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, 57.0f, 2.5f, 0x6D6F74u, 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, 48.0f, 2.6f, 0x86888Du, 255);

    float r = pressed ? (float)(FS_R - 3) : (float)FS_R;
    ep_gfx_fill_circle(g, (float)cx, (float)cy, r, pressed ? 0xCFD2D8u : 0xE6E8ECu, 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, r, 2.2f, 0x7A7D84u, 255);
    ep_gfx_stroke_circle(g, (float)cx, (float)cy, r - 8.0f, 1.4f, 0xC0C3C9u, 200);
    ep_gfx_fill_circle(g, (float)cx - 8.0f, (float)cy - 8.0f, 8.0f, 0xFFFFFFu, 90);

    ep_gfx_text_center(g, cx, cy + 64, label, 0x3A3935u, 2);
}

/* =========================================================================
 * 24-segment RGB LED bar colours, computed from live DSP meter telemetry
 * ========================================================================= */
static float g_led_peak_pos = 0.0f;   /* peak-hold position in segments (0..24) */
static uint32_t g_led_peak_ms = 0;

static void unpack_rgb(uint32_t c, float out[3])
{
    out[0] = (float)((c >> 16) & 0xFFu);
    out[1] = (float)((c >> 8) & 0xFFu);
    out[2] = (float)(c & 0xFFu);
}

static uint32_t pack_rgb(const float c[3], float scale)
{
    int r = (int)roundf(ep_clampf(c[0] * scale, 0.0f, 255.0f));
    int g = (int)roundf(ep_clampf(c[1] * scale, 0.0f, 255.0f));
    int b = (int)roundf(ep_clampf(c[2] * scale, 0.0f, 255.0f));
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

/* Pro-studio VU gradient: emerald -> lime -> yellow -> amber -> red */
static uint32_t vu_color(int seg)
{
    static const uint32_t STOPS[5] = { 0x10E070u, 0x8CE83Au, 0xF2DC2Au, 0xFF9A22u, 0xFF2E2Eu };
    float t = (float)seg / (float)(LED_SEGS - 1) * 4.0f;
    int k = (int)t;
    if (k >= 4) return STOPS[4];
    return ep_rgb_mix(STOPS[k], STOPS[k + 1], t - (float)k);
}

static void compute_led_bar(const ep_lcd_frame_t *f, uint32_t out[LED_SEGS])
{
    bool tuner = f->state[EP_ST_LED_MODE] > 0.5f;
    for (int i = 0; i < LED_SEGS; i++) out[i] = 0x000000u;

    if (!tuner) {
        /* LEVEL: post-FX RMS mapped -54 .. 0 dBFS across 24 segments */
        float rms = f->state[EP_ST_RMS_DB];
        float lvl = ep_clampf((rms + 54.0f) / 54.0f, 0.0f, 1.0f) * (float)LED_SEGS;
        for (int i = 0; i < LED_SEGS; i++) {
            float fill = ep_clampf(lvl - (float)i, 0.0f, 1.0f);
            if (fill > 0.0f) {
                float c[3];
                unpack_rgb(vu_color(i), c);
                out[i] = pack_rgb(c, 0.18f + 0.82f * fill);
            }
        }
        /* Peak-hold segment from post-FX peak-hold dB, with slow decay */
        float pk_db = f->state[EP_ST_PEAK_HOLD_DB];
        float pk = ep_clampf((pk_db + 54.0f) / 54.0f, 0.0f, 1.0f) * (float)LED_SEGS;
        uint32_t now = SDL_GetTicks();
        if (pk >= g_led_peak_pos) {
            g_led_peak_pos = pk;
            g_led_peak_ms = now;
        } else if (now - g_led_peak_ms > 600u) {
            g_led_peak_pos -= 0.06f;
            if (g_led_peak_pos < pk) g_led_peak_pos = pk;
            if (g_led_peak_pos < 0.0f) g_led_peak_pos = 0.0f;
        }
        if (g_led_peak_pos > 0.4f) {
            int pi = (int)ceilf(g_led_peak_pos) - 1;
            if (pi < 0) pi = 0;
            if (pi >= LED_SEGS) pi = LED_SEGS - 1;
            out[pi] = (pi >= LED_SEGS - 3) ? 0xFF5050u : 0xFFFFFFu;
        }
        return;
    }

    /* TUNER: 24-segment high-resolution center-lock strobe meter.
     * Centre pair (segments 11-12) = in tune (emerald). Flat (<0 cents) grows
     * from the centre toward the left, sharp (>0) toward the right, amber near
     * the centre fading to red at the outer ends. The deviation band pulses
     * slowly: the beat rate is proportional to |cents|, so it freezes when the
     * string is in tune (strobe-tuner feel). */
    const int cL = LED_SEGS / 2 - 1;          /* 11 */
    const int cR = LED_SEGS / 2;              /* 12 */
    const int wing = LED_SEGS / 2 - 1;        /* 11 segments per side */
    bool valid = f->state[EP_ST_TUNER_VALID] > 0.5f;
    uint32_t now = SDL_GetTicks();
    if (!valid) {
        for (int i = 0; i < LED_SEGS; i++) out[i] = 0x1A1C22u;
        /* gentle idle pulse on the centre pair so the meter reads "ready" */
        float idle = 0.5f + 0.5f * sinf((float)now * 0.003f);
        out[cL] = out[cR] = pack_rgb((float[3]){ 0x14u, 0x3Au, 0x26u }, 0.5f + 0.5f * idle);
        return;
    }
    float cents = ep_clampf(f->state[EP_ST_TUNER_CENTS], -50.0f, 50.0f);

    if (fabsf(cents) <= 3.0f) {
        /* In tune: bright emerald centre lock with a soft halo */
        float lock = 1.0f - fabsf(cents) / 3.0f;
        out[cL] = out[cR] = pack_rgb((float[3]){ 0x20u, 0xFFu, 0x70u }, 0.75f + 0.25f * lock);
        out[cL - 1] = out[cR + 1] = 0x0C3A22u;
        return;
    }
    out[cL] = out[cR] = 0x0C3A22u;

    /* strobe: ~0.3 Hz at 3 cents ... ~5 Hz at 50 cents */
    float mag = (fabsf(cents) - 3.0f) / 47.0f;        /* 0..1 */
    float strobe_hz = 0.3f + 4.7f * mag;
    float strobe = 0.72f + 0.28f * (0.5f + 0.5f * sinf((float)now * 0.001f * strobe_hz * 2.0f * (float)EP_PI));
    float lit = mag * (float)wing;                   /* segments away from centre */
    for (int k = 0; k < wing; k++) {
        float b = ep_clampf(lit - (float)k, 0.0f, 1.0f);
        if (b <= 0.0f) continue;
        float t = (float)k / (float)(wing - 1);      /* 0 near centre .. 1 outer */
        uint32_t col = (t < 0.5f) ? ep_rgb_mix(0xF2C030u, 0xFF8A22u, t * 2.0f)
                                  : ep_rgb_mix(0xFF8A22u, 0xFF1E2Au, (t - 0.5f) * 2.0f);
        float c[3];
        unpack_rgb(col, c);
        int idx = (cents < 0.0f) ? (cL - 1 - k) : (cR + 1 + k);
        out[idx] = pack_rgb(c, (0.30f + 0.70f * b) * strobe);
    }
}

static void render_chassis(ep_gfx_t *g, const ep_lcd_frame_t *f, const ep_sample_bank_t *bank,
                           int drag_knob, int pressed_fs, zoom_mode_t zoom_mode, bool is_fullscreen, const char *toast,
                           const float enc_angle[3], const bool enc_pressed[3])
{
    ep_gfx_clear(g, 0x181A20u);

    ep_gfx_round_rect_a(g, PEDAL_X + 7, PEDAL_Y + 10, PEDAL_W, PEDAL_H, 30, 0x000000u, 130);

    /* Top-edge coloured jack tabs peeking out of the enclosure */
    static const struct { float mm; float wmm; const char *lbl; uint32_t col; uint32_t edge; } JACKS[4] = {
        {  22.0f, 12.0f, "OUT",   0xEFE8D2u, 0xB8B09Au },
        {  42.0f, 12.0f, "IN",    0xF05A28u, 0xB03E16u },
        {  96.0f,  9.5f, "9V DC", 0x3A3C42u, 0x22242Au },
        { 114.0f, 11.0f, "USB-C", 0x3A3C42u, 0x22242Au },
    };
    for (int i = 0; i < 4; i++) {
        int x = PEDAL_X + (int)roundf(JACKS[i].mm * PX_PER_MM);
        int w = (int)roundf(JACKS[i].wmm * PX_PER_MM);
        ep_gfx_round_rect(g, x, PEDAL_Y - 14, w, 22, 4, JACKS[i].col, JACKS[i].edge, 1);
    }

    /* compact retro-modern warm matte light-gray enclosure (148 x 106 mm) */
    ep_gfx_round_rect(g, PEDAL_X, PEDAL_Y, PEDAL_W, PEDAL_H, 28, 0xDCD9D0u, 0xA29F96u, 3);
    ep_gfx_round_rect(g, PEDAL_X + 6, PEDAL_Y + 6, PEDAL_W - 12, PEDAL_H - 12, 23, 0xE2DFD7u, 0xEAE7E0u, 1);

    draw_screw(g, PEDAL_X + 32, PEDAL_Y + 32);
    draw_screw(g, PEDAL_X + PEDAL_W - 32, PEDAL_Y + 32);
    draw_screw(g, PEDAL_X + 32, PEDAL_Y + PEDAL_H - 32);
    draw_screw(g, PEDAL_X + PEDAL_W - 32, PEDAL_Y + PEDAL_H - 32);

    for (int i = 0; i < 4; i++) {
        int x = PEDAL_X + (int)roundf(JACKS[i].mm * PX_PER_MM);
        int w = (int)roundf(JACKS[i].wmm * PX_PER_MM);
        ep_gfx_text_center(g, x + w / 2, PEDAL_Y + 16, JACKS[i].lbl, 0x52504Au, 1);
    }

    /* Clean top-left wordmark */
    ep_gfx_text(g, PEDAL_X + 62, PEDAL_Y + 44, "ESP-PEDAL", 0x2C2B28u, 2);
    ep_gfx_fill_rect(g, PEDAL_X + 62, PEDAL_Y + 64, 108, 4, 0xF05A28u);

    /* ---------- 24-segment slim RGB LED meter bar (MPC-style), 11 px above the bezel ---------- */
    ep_gfx_round_rect(g, LED_X - 4, LED_Y, LED_W + 8, LED_H, 6, 0x14161Au, 0x8E8B82u, 1);
    ep_gfx_round_rect(g, LED_X - 2, LED_Y + 2, LED_W + 4, LED_H - 4, 4, 0x0C0D10u, 0x0A0B0Du, 1);

    uint32_t leds[LED_SEGS];
    compute_led_bar(f, leds);
    const int seg_w = LED_SEG_W;   /* 19 px = 2.49 mm */
    const int seg_h = LED_SEG_H;   /* 16 px = 2.10 mm */
    for (int i = 0; i < LED_SEGS; i++) {
        /* exact span: segment i occupies its own 1/24 slot of the 640 px width */
        int slot_a = LED_X + (i * LED_W) / LED_SEGS;
        int slot_b = LED_X + ((i + 1) * LED_W) / LED_SEGS;
        int sx = slot_a + (slot_b - slot_a - seg_w) / 2;
        int sy = LED_Y + (LED_H - seg_h) / 2;
        uint32_t col = leds[i];
        int r = (int)((col >> 16) & 0xFFu), gr = (int)((col >> 8) & 0xFFu), b = (int)(col & 0xFFu);
        int maxc = r > gr ? (r > b ? r : b) : (gr > b ? gr : b);
        ep_gfx_fill_rect(g, sx - 1, sy - 1, seg_w + 2, seg_h + 2, 0x1C1F25u);
        if (maxc > 30 && col != 0x1A1C22u) {
            ep_gfx_radial_glow(g, (float)(sx + seg_w / 2), (float)(sy + seg_h / 2), 13.0f, col,
                               (uint8_t)((maxc * 90) / 255));
            ep_gfx_fill_rect(g, sx, sy, seg_w, seg_h, col);
            ep_gfx_hline(g, sx, sy, seg_w, ep_rgb_mix(col, 0xFFFFFFu, 0.45f));
            ep_gfx_hline(g, sx, sy + seg_h - 1, seg_w, ep_rgb_mix(col, 0x000000u, 0.25f));
        } else {
            ep_gfx_fill_rect(g, sx, sy, seg_w, seg_h, 0x262A31u);
            ep_gfx_hline(g, sx, sy, seg_w, 0x30353Du);
        }
    }

    /* ---------- Physical orange LED MODE button (slim, right of the LED bar) ---------- */
    bool is_tuner = f->state[EP_ST_LED_MODE] > 0.5f;
    ep_gfx_text_center(g, BTN_LED_X + BTN_LED_W / 2, BTN_LED_Y - 13, "LED MODE", 0x4E4C46u, 1);
    ep_gfx_round_rect(g, BTN_LED_X + 1, BTN_LED_Y + BTN_LED_SHADOW, BTN_LED_W, BTN_LED_H, 6, 0x000000u, 0x000000u, 0);
    ep_gfx_round_rect(g, BTN_LED_X, BTN_LED_Y, BTN_LED_W, BTN_LED_H, 6, 0x2B2D31u, 0x8E8B82u, 1);
    ep_gfx_round_rect(g, BTN_LED_X + 3, BTN_LED_Y + 3, BTN_LED_W - 6, BTN_LED_H - 6, 4, 0xF05A28u, 0xFF8354u, 1);
    ep_gfx_text_center(g, BTN_LED_X + BTN_LED_W / 2, BTN_LED_Y + BTN_LED_H / 2 - 3, is_tuner ? "TUN" : "LVL", 0xFFFFFFu, 1);

    /* LVL / TUN indicator dots stacked beside the button */
    int lx = BTN_LED_X + BTN_LED_W + 12;
    ep_gfx_fill_circle(g, (float)(lx + 4), (float)(BTN_LED_Y + 7), 3.5f, is_tuner ? 0x9C9990u : 0x42D874u, 255);
    ep_gfx_text(g, lx + 12, BTN_LED_Y + 4, "LVL", 0x46443Eu, 1);
    ep_gfx_fill_circle(g, (float)(lx + 4), (float)(BTN_LED_Y + 21), 3.5f, is_tuner ? 0x3EC8FFu : 0x9C9990u, 255);
    ep_gfx_text(g, lx + 12, BTN_LED_Y + 18, "TUN", 0x46443Eu, 1);

    /* ---------- 3.49" panoramic black glass bezel + 1:1 640x172 LCD ---------- */
    ep_gfx_round_rect_a(g, BEZEL_X + 4, BEZEL_Y + 6, BEZEL_W, BEZEL_H, 16, 0x000000u, 60);
    ep_gfx_round_rect(g, BEZEL_X, BEZEL_Y, BEZEL_W, BEZEL_H, 16, 0x0E1014u, 0x3C3F47u, 2);
    /* subtle glass highlight along the top edge */
    ep_gfx_hline(g, BEZEL_X + 24, BEZEL_Y + 3, BEZEL_W - 48, 0x2A2D34u);
    ep_gfx_stroke_rect(g, LCD_X - 1, LCD_Y - 1, EP_LCD_W + 2, EP_LCD_H + 2, 0x262932u);
    ep_gfx_blit(g, LCD_X, LCD_Y, g_lcd_buf, EP_LCD_W, EP_LCD_H);

    /* ---------- 3 Physical EC11 endless rotary encoders (directly below LCD) ---------- */
    static const uint32_t KNOB_CAP[3] = { 0xEAE5D8u, 0xF05A28u, 0x2F3238u };
    static const uint32_t KNOB_MARK[3] = { 0x3A3A3Au, 0xFFF4ECu, 0xF5F5F0u };
    for (int i = 0; i < 3; i++) {
        draw_encoder(g, KNOB_X[i], KNOB_Y, enc_angle ? enc_angle[i] : 0.0f, KNOB_CAP[i], KNOB_MARK[i], i,
                     drag_knob == i, enc_pressed && enc_pressed[i]);
    }

    /* ---------- Red bypass LED above the center footswitch ---------- */
    bool bypassed = f->state[EP_ST_BYPASS] > 0.5f;
    int by_x = FS_X[1], by_y = FS_Y - 80;
    ep_gfx_fill_circle(g, (float)by_x, (float)by_y, 11.0f, 0x42444Au, 255);
    if (!bypassed) {
        ep_gfx_radial_glow(g, (float)by_x, (float)by_y, 28.0f, 0xFF2828u, 155);
        ep_gfx_fill_circle(g, (float)by_x, (float)by_y, 7.5f, 0xFF3636u, 255);
        ep_gfx_fill_circle(g, (float)(by_x - 2), (float)(by_y - 2), 2.6f, 0xFFC8C8u, 220);
    } else {
        ep_gfx_fill_circle(g, (float)by_x, (float)by_y, 7.5f, 0x4C1B1Bu, 255);
    }

    draw_footswitch(g, FS_X[0], FS_Y, "NEXT FX",     pressed_fs == 0);
    draw_footswitch(g, FS_X[1], FS_Y, "BYPASS",      pressed_fs == 1);
    draw_footswitch(g, FS_X[2], FS_Y, "FX ON/OFF",   pressed_fs == 2);

    /* ---------- Bottom Dark Transport Bar ---------- */
    ep_gfx_fill_rect(g, 0, BAR_Y, WIN_W, BAR_H, 0x111318u);
    ep_gfx_hline(g, 0, BAR_Y, WIN_W, 0x2A2E39u);

    bool playing = f->state[EP_ST_PLAYING] > 0.5f;
    bool looping = f->state[EP_ST_LOOP] > 0.5f;

    ep_gfx_round_rect(g, R_PLAY.x, R_PLAY.y, R_PLAY.w, R_PLAY.h, 6,
                      playing ? 0x224F32u : 0x262B36u, playing ? 0x4CE88Au : 0x4A5264u, 1);
    ep_gfx_text_center(g, R_PLAY.x + R_PLAY.w / 2, R_PLAY.y + 11,
                       playing ? "|| STOP" : "> PLAY", playing ? 0x7AFFA8u : 0xECEEF2u, 2);

    ep_gfx_round_rect(g, R_LOOP.x, R_LOOP.y, R_LOOP.w, R_LOOP.h, 6,
                      looping ? 0x24344Au : 0x20242Eu, looping ? 0x5CC8FFu : 0x3D4454u, 1);
    ep_gfx_text_center(g, R_LOOP.x + R_LOOP.w / 2, R_LOOP.y + 11,
                       "LOOP", looping ? 0x8CE0FFu : 0x8C94A6u, 2);

    ep_gfx_round_rect(g, R_SPREV.x, R_SPREV.y, R_SPREV.w, R_SPREV.h, 6, 0x20242Eu, 0x3D4454u, 1);
    ep_gfx_text_center(g, R_SPREV.x + R_SPREV.w / 2, R_SPREV.y + 11, "<", 0xDCE0EAu, 2);

    int sbox_x = R_SPREV.x + R_SPREV.w + 4;
    int sbox_w = R_SNEXT.x - 4 - sbox_x;
    ep_gfx_round_rect(g, sbox_x, R_SPREV.y, sbox_w, R_SPREV.h, 6, 0x171A22u, 0x2D3342u, 1);
    char sname[192];
    bool is_voice;
    if (g_live.active) {
        /* LIVE IN: show the active capture device (upper case, clipped to the box) */
        size_t k = 0;
        const char *dn = g_live.ndev > 0 ? g_live.names[g_live.cur] : "NO INPUT";
        for (; dn[k] && k < sizeof(sname) - 1; k++) sname[k] = (char)toupper((unsigned char)dn[k]);
        sname[k] = 0;
        is_voice = false;
    } else {
        snprintf(sname, sizeof(sname), "%s", sample_label(ep_samples_current_name(bank)));
        is_voice = strstr(ep_samples_current_name(bank), "voice") != NULL;
    }
    /* Clip to the inner box (6 px padding) and shrink unknown/long names so the
     * text can never overflow into the < / > buttons. */
    ep_gfx_set_clip(g, sbox_x + 6, R_SPREV.y, sbox_w - 12, R_SPREV.h);
    int s_sc = ep_gfx_text_w(sname, 2) <= sbox_w - 12 ? 2 : 1;
    ep_gfx_text_center(g, sbox_x + sbox_w / 2, R_SPREV.y + (s_sc == 2 ? 11 : 14), sname,
                       g_live.active ? 0x5CF6FFu : (is_voice ? 0xFF9BE8u : 0xDCE2EEu), s_sc);
    ep_gfx_reset_clip(g);

    ep_gfx_round_rect(g, R_SNEXT.x, R_SNEXT.y, R_SNEXT.w, R_SNEXT.h, 6, 0x20242Eu, 0x3D4454u, 1);
    ep_gfx_text_center(g, R_SNEXT.x + R_SNEXT.w / 2, R_SNEXT.y + 11, ">", 0xDCE0EAu, 2);

    ep_gfx_round_rect(g, R_ZOOM.x, R_ZOOM.y, R_ZOOM.w, R_ZOOM.h, 6, 0x252B38u, 0xF5D28Cu, 1);
    ep_gfx_text_center(g, R_ZOOM.x + R_ZOOM.w / 2, R_ZOOM.y + 11,
                       zoom_mode_label(zoom_mode), 0xF5D28Cu, 2);

    ep_gfx_round_rect(g, R_FULL.x, R_FULL.y, R_FULL.w, R_FULL.h, 6,
                      is_fullscreen ? 0x3A2618u : 0x20242Eu, is_fullscreen ? 0xFF8A3Du : 0x4A5264u, 1);
    ep_gfx_text_center(g, R_FULL.x + R_FULL.w / 2, R_FULL.y + 11,
                       is_fullscreen ? "WIN [F]" : "FULL", is_fullscreen ? 0xFFB08Au : 0xDCE0EAu, 2);

    ep_gfx_round_rect(g, R_SHOT.x, R_SHOT.y, R_SHOT.w, R_SHOT.h, 6, 0x20242Eu, 0x4A5264u, 1);
    ep_gfx_text_center(g, R_SHOT.x + R_SHOT.w / 2, R_SHOT.y + 11, "PNG", 0xB8C0D0u, 2);

    /* VOICE: jump straight to the next real human speech loop (for testing Vox Morph) */
    ep_gfx_round_rect(g, R_VOICE.x, R_VOICE.y, R_VOICE.w, R_VOICE.h, 6, 0x2A1430u, 0xFF6CD8u, 1);
    ep_gfx_text_center(g, R_VOICE.x + R_VOICE.w / 2, R_VOICE.y + 11, "VOICE", 0xFF9BE8u, 2);

    /* LIVE IN: guitar / mic live input from the Mac (bright cyan when active, red dot = signal) */
    ep_gfx_round_rect(g, R_LIVE.x, R_LIVE.y, R_LIVE.w, R_LIVE.h, 6,
                      g_live.active ? 0x0E4A55u : 0x16262Cu, g_live.active ? 0x3CF0FFu : 0x2E7C8Au, g_live.active ? 2 : 1);
    ep_gfx_text_center(g, R_LIVE.x + R_LIVE.w / 2 + 5, R_LIVE.y + 11, "LIVE IN", g_live.active ? 0xB8FBFFu : 0x6FC4D0u, 2);
    ep_gfx_fill_circle(g, (float)(R_LIVE.x + 11), (float)(R_LIVE.y + R_LIVE.h / 2), 4.0f,
                       g_live.active ? (g_live.in_level > 0.003f ? 0xFF3B3Bu : 0xFF9A9Au) : 0x3A4A50u, 255);

    if (toast && toast[0]) {
        ep_gfx_text_right(g, WIN_W - 14, BAR_Y + 21, toast, 0x7AFFA8u, 2);
    } else {
        ep_gfx_text_right(g, WIN_W - 8, BAR_Y + 14, "SPACE PLAY", 0x8A92A6u, 1);
        ep_gfx_text_right(g, WIN_W - 8, BAR_Y + 28, "M LIVE IN", 0x8A92A6u, 1);
    }
}


/* ---------- SDL2 Audio Callback (48 kHz Stereo Float32) ---------- */
static void audio_callback(void *userdata, Uint8 *stream, int len)
{
    ep_sim_t *sim = (ep_sim_t *)userdata;
    float *out = (float *)stream;
    int frames = len / (int)(sizeof(float) * 2);
    if (frames <= 0) return;

    float mono[1024];
    float live[1024];
    int done = 0;
    while (done < frames) {
        int chunk = frames - done;
        if (chunk > 1024) chunk = 1024;
        if (g_live.active) {
            live_pull(live, chunk);
            live_condition(live, chunk);
            ep_sim_process_input(sim, live, mono, chunk);
        } else {
            ep_sim_process_block(sim, mono, chunk);
        }
        for (int i = 0; i < chunk; i++) {
            float v = mono[i];
            out[(done + i) * 2 + 0] = v;
            out[(done + i) * 2 + 1] = v;
        }
        done += chunk;
    }
}

/* ---------- Headless Screenshot Helpers ---------- */
static void pump_audio_for_visuals(ep_sim_t *sim, int blocks)
{
    float tmp[256];
    for (int i = 0; i < blocks; i++) {
        ep_sim_process_block(sim, tmp, 256);
    }
}

static bool write_front_screenshot(ep_sim_t *sim, const ep_sample_bank_t *bank, const char *path)
{
    ep_sim_set_effect(sim, 0);
    ep_sim_set_bypass(sim, 0);
    ep_sim_set_led_mode(sim, 0);
    ep_sim_set_loop(sim, 1);
    ep_sim_set_playing(sim, 1);
    ep_sim_seek(sim, 0.14f);
    pump_audio_for_visuals(sim, 60);

    ep_lcd_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    ep_lcd_capture_frame(sim, &frame, 1.4f);

    ep_gfx_t lcd_g, win_g;
    ep_gfx_init(&lcd_g, g_lcd_buf, EP_LCD_W, EP_LCD_H);
    ep_lcd_render(&lcd_g, &frame);

    ep_gfx_init(&win_g, g_win_buf, WIN_W, WIN_H);
    render_chassis(&win_g, &frame, bank, -1, -1, ZOOM_FIT, false, NULL, NULL, NULL);

    return save_png_argb8888(path, g_win_buf, WIN_W, WIN_H);
}

static bool write_6screens_grid(ep_sim_t *sim, const char *path)
{
    const int pad = 20;
    const int hdr_h = 26;
    const int cell_w = EP_LCD_W + 12;
    const int cell_h = EP_LCD_H + hdr_h + 12;
    const int gw = pad * 2 + cell_w;
    const int gh = 34 + pad + EP_SIM_NUM_EFFECTS * (cell_h + pad);

    uint32_t *grid = (uint32_t *)malloc((size_t)(gw * gh) * sizeof(uint32_t));
    if (!grid) return false;

    ep_gfx_t gg;
    ep_gfx_init(&gg, grid, gw, gh);
    ep_gfx_clear(&gg, 0x101218u);
    ep_gfx_text_center(&gg, gw / 2, 12,
                       "ESP-PEDAL NATIVE SDL2 SIMULATOR  //  6 PROGRAMMABLE PANORAMIC 640x172 C11 LCD APPS",
                       0xECEEF2u, 1);

    ep_gfx_t lcd_g;
    ep_gfx_init(&lcd_g, g_lcd_buf, EP_LCD_W, EP_LCD_H);

    for (int fx = 0; fx < EP_SIM_NUM_EFFECTS; fx++) {
        ep_sim_set_effect(sim, fx);
        ep_sim_set_bypass(sim, 0);
        ep_sim_set_led_mode(sim, (fx == 2) ? 1 : 0);
        ep_sim_set_loop(sim, 1);
        ep_sim_set_playing(sim, 1);
        ep_sim_seek(sim, 0.15f + 0.04f * (float)fx);
        pump_audio_for_visuals(sim, 55);

        ep_lcd_frame_t frame;
        memset(&frame, 0, sizeof(frame));
        ep_lcd_capture_frame(sim, &frame, 1.2f + 0.7f * (float)fx);
        ep_lcd_render(&lcd_g, &frame);

        int x0 = pad;
        int y0 = 34 + pad + fx * (cell_h + pad);

        ep_gfx_round_rect(&gg, x0, y0, cell_w, cell_h, 8, 0x1A1E28u, 0x353C4Eu, 1);
        char title[48];
        snprintf(title, sizeof(title), "%d. %s (640x172)", fx + 1, ep_sim_effect_name(fx));
        ep_gfx_text(&gg, x0 + 8, y0 + 9, title, 0xD8DCE8u, 1);
        ep_gfx_blit(&gg, x0 + 6, y0 + hdr_h + 4, g_lcd_buf, EP_LCD_W, EP_LCD_H);
    }

    bool ok = save_png_argb8888(path, grid, gw, gh);
    free(grid);
    return ok;
}

/* Headless Multi-FX chain screenshots: 3 effects ON (Overdrive, Optical Vibe, Echo). */
static bool write_chain_screenshot(ep_sim_t *sim, const ep_sample_bank_t *bank, const char *path, bool editor)
{
    ep_chain_state_t cs;
    ep_sim_chain_set_mode(sim, true);
    ep_sim_chain_get_state(sim, &cs);
    for (int pos = 0; pos < EP_CHAIN_MAX_SLOTS; pos++) {
        int e = cs.order[pos];
        ep_sim_chain_set_enabled(sim, pos, e == 0 || e == 5 || e == 3);
    }
    ep_sim_chain_get_state(sim, &cs);
    for (int pos = 0; pos < EP_CHAIN_MAX_SLOTS; pos++) {
        if (cs.order[pos] == (editor ? 0 : 5)) ep_sim_chain_focus_slot(sim, pos);
    }
    ep_sim_set_bypass(sim, 0);
    ep_sim_set_led_mode(sim, 0);
    ep_sim_set_loop(sim, 1);
    ep_sim_set_playing(sim, 1);
    ep_sim_seek(sim, 0.14f);
    pump_audio_for_visuals(sim, 60);

    ep_lcd_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    ep_lcd_capture_frame(sim, &frame, 1.4f);
    frame.chain_editor = editor;

    ep_gfx_t lcd_g, win_g;
    ep_gfx_init(&lcd_g, g_lcd_buf, EP_LCD_W, EP_LCD_H);
    ep_lcd_render(&lcd_g, &frame);
    ep_gfx_init(&win_g, g_win_buf, WIN_W, WIN_H);
    render_chassis(&win_g, &frame, bank, -1, -1, ZOOM_FIT, false, NULL, NULL, NULL);
    return save_png_argb8888(path, g_win_buf, WIN_W, WIN_H);
}

/* ---------- Smart Resizable / Zoom Window Sizing Helper ---------- */
static void apply_window_scale(SDL_Window *win, zoom_mode_t mode)
{
    SDL_SetWindowFullscreen(win, 0);

    SDL_Rect usable = { 0, 0, 1440, 900 };
    int disp = SDL_GetWindowDisplayIndex(win);
    if (disp < 0) disp = 0;
    if (SDL_GetDisplayUsableBounds(disp, &usable) != 0 || usable.w < 400 || usable.h < 300) {
        usable.x = 0; usable.y = 0; usable.w = 1440; usable.h = 900;
    }
    int max_w = (int)((float)usable.w * 0.94f);
    int max_h = (int)((float)usable.h * 0.90f);

    float factor = 1.0f;
    if (mode == ZOOM_FIT) {
        float fw = (float)max_w / (float)WIN_W;
        float fh = (float)max_h / (float)WIN_H;
        factor = (fw < fh) ? fw : fh;
        if (factor < 0.85f) factor = 0.85f;
        if (factor > 2.00f) factor = 2.00f;
    } else if (mode == ZOOM_1_1_MM) {
        float ddpi = 0.0f, hdpi = 0.0f, vdpi = 0.0f;
        if (SDL_GetDisplayDPI(disp, &ddpi, &hdpi, &vdpi) != 0 || ddpi < 50.0f || ddpi > 400.0f) {
            ddpi = 127.0f;
        }
        float pts_per_mm = ddpi / 25.4f;
        factor = pts_per_mm / PX_PER_MM;
        if (factor < 0.65f) factor = 0.65f;
        if (factor > 1.35f) factor = 1.35f;
    } else if (mode == ZOOM_100) {
        factor = 1.00f;
    } else if (mode == ZOOM_125) {
        factor = 1.25f;
    } else if (mode == ZOOM_150) {
        factor = 1.50f;
    }

    int w = (int)roundf((float)WIN_W * factor);
    int h = (int)roundf((float)WIN_H * factor);
    if (mode != ZOOM_1_1_MM) {
        if (w > max_w || h > max_h) {
            float clamp_f = fminf((float)max_w / (float)WIN_W, (float)max_h / (float)WIN_H);
            w = (int)roundf((float)WIN_W * clamp_f);
            h = (int)roundf((float)WIN_H * clamp_f);
        }
    }
    SDL_SetWindowSize(win, w, h);
    SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED_DISPLAY(disp), SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
}

/* Friendly names for the looping sample selector (scale 2, fits the sample box). */
static const char *sample_label(const char *file)
{
    static const struct { const char *file; const char *label; } map[] = {
        { "real_single_coil_riff.wav",     "SINGLE COIL" },
        { "real_humbucker_chords.wav",     "HUMBUCKER CHORDS" },
        { "real_clean_lead.wav",           "CLEAN LEAD" },
        { "real_open_strings.wav",         "OPEN STRINGS" },
        { "real_blues_lick.wav",           "BLUES LICK" },
        { "real_expressive_solo.wav",      "EXPRESSIVE SOLO" },
        { "real_melodic_phrase.wav",       "MELODIC PHRASE" },
        { "real_voice_female_speech.wav",  "VOICE 1 F" },
        { "real_voice_male_epic.wav",      "VOICE 2 M" },
        { "real_voice_story_narration.wav","VOICE 3" },
    };
    if (!file) return "";
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (strcmp(map[i].file, file) == 0) return map[i].label;
    return file;
}

/* Index of the next/previous voice clip (dir +1/-1), or -1 if none. */
static int find_voice_sample(const ep_sample_bank_t *bank, int dir)
{
    if (bank->count <= 0) return -1;
    int cur = bank->current < 0 ? 0 : bank->current;
    for (int k = 1; k <= bank->count; k++) {
        int i = ((cur + dir * k) % bank->count + bank->count) % bank->count;
        if (strstr(bank->names[i], "voice") != NULL) return i;
    }
    return -1;
}

/* Load every WAV from all candidate sample folders (merged, de-duplicated by
 * file name). The Mac app runs with cwd = native_sim/, where "../samples" holds
 * only the 4 original guitar clips while the 3 real_voice_*.wav clips (and 3
 * extra guitar clips) live in "../mac_sim/samples". The old code stopped at the
 * first non-empty folder, so the voice clips were never in the bank and VOICE
 * silently did nothing. */
static void scan_all_sample_dirs(ep_sample_bank_t *bank, const char *samples_dir)
{
    if (samples_dir) ep_samples_scan_dir(bank, samples_dir);
    ep_samples_scan_dir(bank, "samples");
    ep_samples_scan_dir(bank, "../samples");
    ep_samples_scan_dir(bank, "../mac_sim/samples");
    ep_samples_scan_dir(bank, "../../mac_sim/samples");
    ep_samples_scan_dir(bank, "mac_sim/samples");
    /* Running as the real Mach-O inside "/Applications/ESP-Pedal Simulator.app/Contents/MacOS":
     * cwd is usually "/", so also look relative to the executable and at the install folder. */
    char *base = SDL_GetBasePath();
    if (base) {
        static const char *rel[] = { "samples", "../Resources/samples", "../samples",
                                     "../../../samples", "../../../mac_sim/samples",
                                     "../../../../samples", "../../../../mac_sim/samples" };
        for (size_t i = 0; i < sizeof(rel) / sizeof(rel[0]); i++) {
            char pth[1200];
            snprintf(pth, sizeof(pth), "%s%s", base, rel[i]);
            ep_samples_scan_dir(bank, pth);
        }
        SDL_free(base);
    }
    /* Optional extra folder, e.g. the unpacked Mac bundle in the user's home directory. */
    const char *home = getenv("HOME");
    if (home && *home) {
        static const char *home_rel[] = { "/esp-pedal-native-sim/esp-pedal-native-sim-mac/samples",
                                          "/esp-pedal-native-sim/esp-pedal-native-sim-mac/mac_sim/samples" };
        for (size_t i = 0; i < sizeof(home_rel) / sizeof(home_rel[0]); i++) {
            char pth[1200];
            snprintf(pth, sizeof(pth), "%s%s", home, home_rel[i]);
            ep_samples_scan_dir(bank, pth);
        }
    }
}

/* Switch the looping sample (< / > / [ / ]) WITHOUT stopping playback:
 * ep_sim_load_wav() stops the transport, so remember playing/loop and restore
 * them; the new clip starts at sample 0 and keeps looping. */
static bool switch_sample_keep_playing(ep_sample_bank_t *bank, ep_sim_t *sim, int idx)
{
    float st[EP_SIM_STATE_FLOATS];
    ep_sim_get_state(sim, st);
    bool was_playing = st[EP_ST_PLAYING] > 0.5f;
    bool was_loop = st[EP_ST_LOOP] > 0.5f;
    if (!ep_samples_load_index(bank, sim, idx)) return false;
    ep_sim_set_loop(sim, was_loop ? 1 : 0);
    if (was_playing) ep_sim_set_playing(sim, 1);
    return true;
}

/* VOICE button / V key: next real human speech clip, loop + play ON. */
static int select_next_voice(ep_sample_bank_t *bank, ep_sim_t *sim)
{
    int vi = find_voice_sample(bank, +1);
    if (vi < 0) return -1;
    if (!ep_samples_load_index(bank, sim, vi)) return -1;
    ep_sim_set_loop(sim, 1);
    ep_sim_set_playing(sim, 1);
    return vi;
}

/* ---------- EC11 endless encoder model ---------- */
#define ENC_STEP        0.02f    /* parameter change per detent (mouse wheel notch) */
#define ENC_DRAG_PX     160.0f   /* vertical drag pixels for a full 0..1 sweep */
#define ENC_RAD_PER_UNIT ((float)(2.0 * EP_PI) * 0.75f) /* visual spin: 270 deg per full sweep */
#define ENC_CLICK_PX    4        /* movement below this on release = push (click) */

/* Relative turn: adds delta to the focused effect's parameter (clamped 0..1)
 * and spins the encoder's own angle by the requested amount. */
static void encoder_turn(ep_sim_t *sim, int k, float delta, float enc_angle[3])
{
    if (k < 0 || k > 2 || delta == 0.0f) return;
    float st[EP_SIM_STATE_FLOATS];
    ep_sim_get_state(sim, st);
    float nv = ep_clampf(st[EP_ST_POT0 + k] + delta, 0.0f, 1.0f);
    ep_sim_set_pot(sim, k, nv);
    if (enc_angle) {
        enc_angle[k] += delta * ENC_RAD_PER_UNIT;
        enc_angle[k] = fmodf(enc_angle[k], (float)(2.0 * EP_PI));
    }
}

/* EC11 push: reset this parameter of the selected effect to its default. */
static void encoder_push_reset(ep_sim_t *sim, int k)
{
    if (k < 0 || k > 2) return;
    float st[EP_SIM_STATE_FLOATS];
    ep_sim_get_state(sim, st);
    int fx = (int)roundf(st[EP_ST_EFFECT]);
    if (fx < 0 || fx >= EP_SIM_NUM_EFFECTS) fx = 0;
    ep_sim_set_pot(sim, k, DEFAULT_POTS[fx][k]);
}

/* ---------- Effect navigation helpers (17 effects, 6 per page) ---------- */
#define EP_NAV_PAGES ((EP_CHAIN_MAX_SLOTS + 5) / 6)

static int focus_page(ep_sim_t *sim)
{
    ep_chain_state_t cs;
    ep_sim_chain_get_state(sim, &cs);
    return cs.focus_pos / 6;
}

static int current_page(ep_sim_t *sim, int chain_page)
{
    return chain_page < 0 ? focus_page(sim) : chain_page;
}

/* LCD bottom OS/SDK parameter bar used as 3 direct touch sliders.
 * Geometry mirrors ep_sdk_draw_pot_bar(): column i, track bx = col.x + 8,
 * bw = col.w - 16, fill spans bx+2 .. bx+2 + (bw-4)*norm. Returns the pot
 * index (0..2) for an LCD point inside the pot bar, else -1; *val gets the
 * horizontal position mapped to 0..1. */
static int potbar_slider_hit(int lx, int ly, float *val)
{
    const int y0 = EP_LCD_H - EP_LCD_POTBAR_H; /* 130 */
    if (ly < y0 || ly >= EP_LCD_H || lx < 0 || lx >= EP_LCD_W) return -1;
    int pot = lx / (EP_LCD_W / EP_NUM_POTS);
    if (pot >= EP_NUM_POTS) pot = EP_NUM_POTS - 1;
    ep_rect_t col = ep_ui_pot_bar_column(pot);
    int bx = col.x + 8, bw = col.w - 16;
    float v = (float)(lx - (bx + 2)) / (float)(bw - 4);
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    if (val) *val = v;
    return pot;
}

/* Vox Morph PITCH/FMT XY pad (touch drag sets Pitch = X and Formant = Y).
 * Geometry mirrors the Vox Morph renderer (render_vox_morph): pad px=6, py=vp.y+4, pw=148, phh=vp.h-8;
 * dot ox = px+14 + pitch*(pw-28), oy = py+phh-12 - form*(phh-32). vp.y = status strip. */
static bool vm_xy_map(int lx, int ly, float *pitch, float *form)
{
    const int y0 = EP_LCD_STATUS_H;
    const int vph = EP_LCD_H - EP_LCD_STATUS_H - EP_LCD_POTBAR_H; /* 106 */
    const int px = 6, py = y0 + 4, pw = 148, phh = vph - 8;
    if (lx < px || lx >= px + pw || ly < py || ly >= py + phh) return false;
    float p = (float)(lx - (px + 14)) / (float)(pw - 28);
    float fm = (float)((py + phh - 12) - ly) / (float)(phh - 32);
    if (pitch) *pitch = ep_clampf(p, 0.0f, 1.0f);
    if (form) *form = ep_clampf(fm, 0.0f, 1.0f);
    return true;
}

/* True when the Vox Morph effect screen (not editor / picker) is showing. */
static bool vm_screen_visible(ep_sim_t *sim, bool chain_editor, bool picker_open)
{
    if (chain_editor || picker_open) return false;
    float st[EP_SIM_STATE_FLOATS];
    ep_sim_get_state(sim, st);
    return (int)roundf(st[EP_ST_EFFECT]) == 6;
}

static void vm_xy_apply(ep_sim_t *sim, int lx, int ly)
{
    float p = 0.0f, fm = 0.0f;
    if (!vm_xy_map(lx, ly, &p, &fm)) return;
    ep_sim_set_pot(sim, 0, p);
    ep_sim_set_pot(sim, 1, fm);
}

/* Optional interaction trace (EP_SIM_TRACE=1): logs transport/sample/encoder
 * state after user input, used by the automated GUI tests. */
static bool g_trace = false;
static void trace_state(ep_sim_t *sim, const ep_sample_bank_t *bank, const char *what, const float enc_angle[3])
{
    if (!g_trace) return;
    float st[EP_SIM_STATE_FLOATS];
    ep_sim_get_state(sim, st);
    ep_chain_state_t cs;
    ep_sim_chain_get_state(sim, &cs);
    static char last[512] = "";
    char cur[512];
    snprintf(cur, sizeof(cur), "sample=%s playing=%d loop=%d fx=%d(%s) p=[%.3f %.3f %.3f] enc=[%.3f %.3f %.3f]",
            ep_samples_current_name(bank), st[EP_ST_PLAYING] > 0.5f, st[EP_ST_LOOP] > 0.5f,
            cs.focus_effect, ep_sim_effect_name(cs.focus_effect),
            st[EP_ST_POT0], st[EP_ST_POT0 + 1], st[EP_ST_POT0 + 2],
            enc_angle ? enc_angle[0] : 0.0f, enc_angle ? enc_angle[1] : 0.0f, enc_angle ? enc_angle[2] : 0.0f);
    if (strcmp(cur, last) == 0) return;
    snprintf(last, sizeof(last), "%s", cur);
    fprintf(stderr, "TRACE %-14s %s\n", what, cur);
}

/* Headless logic self-test. */
static int run_self_test(ep_sim_t *sim, ep_sample_bank_t *bank)
{
    int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (cond) { printf("PASS: " __VA_ARGS__); } else { fails++; printf("FAIL: " __VA_ARGS__); } printf("\n"); } while (0)
    float st[EP_SIM_STATE_FLOATS];

    /* samples: all 3 voice clips present */
    int nv = 0;
    for (int i = 0; i < bank->count; i++) if (strstr(bank->names[i], "real_voice_") != NULL) nv++;
    CHECK(nv == 3, "bank has 3 real_voice_*.wav clips (found %d of %d samples)", nv, bank->count);

    /* < / > keep playing + loop */
    ep_sim_set_loop(sim, 1);
    ep_sim_set_playing(sim, 1);
    for (int k = 0; k < bank->count + 1; k++) {
        int before = bank->current;
        switch_sample_keep_playing(bank, sim, bank->current + 1);
        ep_sim_get_state(sim, st);
        CHECK(bank->current != before && st[EP_ST_PLAYING] > 0.5f && st[EP_ST_LOOP] > 0.5f && st[EP_ST_POSITION] < 0.05f,
              "> next sample %s: playing=%d loop=%d pos=%.3f", ep_samples_current_name(bank),
              st[EP_ST_PLAYING] > 0.5f, st[EP_ST_LOOP] > 0.5f, st[EP_ST_POSITION]);
    }
    switch_sample_keep_playing(bank, sim, bank->current - 1);
    ep_sim_get_state(sim, st);
    CHECK(st[EP_ST_PLAYING] > 0.5f && st[EP_ST_LOOP] > 0.5f, "< prev sample %s keeps playing=%d loop=%d",
          ep_samples_current_name(bank), st[EP_ST_PLAYING] > 0.5f, st[EP_ST_LOOP] > 0.5f);
    /* stopped stays stopped when switching */
    ep_sim_set_playing(sim, 0);
    switch_sample_keep_playing(bank, sim, bank->current + 1);
    ep_sim_get_state(sim, st);
    CHECK(st[EP_ST_PLAYING] < 0.5f, "switching while stopped keeps stopped (playing=%d)", st[EP_ST_PLAYING] > 0.5f);

    /* VOICE cycles through the 3 clips, loop + play on */
    ep_sim_set_playing(sim, 0);
    ep_sim_set_loop(sim, 0);
    static char seen_buf[3][128];
    for (int k = 0; k < 4; k++) {
        int vi = select_next_voice(bank, sim);
        ep_sim_get_state(sim, st);
        const char *nm = ep_samples_current_name(bank);
        CHECK(vi >= 0 && strstr(nm, "real_voice_") != NULL && st[EP_ST_PLAYING] > 0.5f && st[EP_ST_LOOP] > 0.5f,
              "VOICE press %d -> %s playing=%d loop=%d", k + 1, nm, st[EP_ST_PLAYING] > 0.5f, st[EP_ST_LOOP] > 0.5f);
        if (k < 3) snprintf(seen_buf[k], sizeof(seen_buf[k]), "%s", nm);
        else CHECK(strcmp(seen_buf[0], nm) == 0, "VOICE wraps around to %s", nm);
    }
    CHECK(strcmp(seen_buf[0], seen_buf[1]) && strcmp(seen_buf[1], seen_buf[2]) && strcmp(seen_buf[0], seen_buf[2]),
          "VOICE selects 3 different clips: %s, %s, %s", seen_buf[0], seen_buf[1], seen_buf[2]);
    CHECK(pt_in_rect(R_VOICE.x + R_VOICE.w / 2, R_VOICE.y + R_VOICE.h / 2, R_VOICE), "VOICE button hitbox contains its centre (%d,%d)",
          R_VOICE.x + R_VOICE.w / 2, R_VOICE.y + R_VOICE.h / 2);

    /* encoders */
    float ang[3] = { 0.0f, 0.0f, 0.0f };
    ep_sim_chain_set_mode(sim, true);
    ep_sim_chain_focus_slot(sim, 0);
    ep_sim_get_state(sim, st);
    float p0 = st[EP_ST_POT0];
    encoder_turn(sim, 0, 5 * ENC_STEP, ang);
    ep_sim_get_state(sim, st);
    CHECK(fabsf(st[EP_ST_POT0] - ep_clampf(p0 + 0.10f, 0, 1)) < 1e-4f && ang[0] > 0.0f,
          "encoder 1 +5 detents: param %.3f -> %.3f, angle %.3f rad", p0, st[EP_ST_POT0], ang[0]);
    encoder_turn(sim, 0, -2 * ENC_STEP, ang);
    float a_before = ang[0];
    ep_sim_get_state(sim, st);
    float pb = st[EP_ST_POT0];
    for (int k = 0; k < EP_CHAIN_MAX_SLOTS; k++) ep_sim_chain_focus_step(sim, +1);
    ep_sim_chain_focus_slot(sim, 6);
    CHECK(ang[0] == a_before, "encoder angle unchanged after switching effects (%.3f)", ang[0]);
    ep_sim_chain_focus_slot(sim, 0);
    ep_sim_get_state(sim, st);
    CHECK(fabsf(st[EP_ST_POT0] - pb) < 1e-4f, "param restored when returning to effect (%.3f)", st[EP_ST_POT0]);
    ep_sim_chain_focus_slot(sim, 3);
    ep_sim_get_state(sim, st);
    float e3 = st[EP_ST_POT0];
    encoder_turn(sim, 0, ENC_STEP, ang);
    ep_sim_get_state(sim, st);
    CHECK(fabsf(st[EP_ST_POT0] - ep_clampf(e3 + ENC_STEP, 0, 1)) < 1e-4f, "relative turn on Echo: %.3f -> %.3f", e3, st[EP_ST_POT0]);
    for (int k = 0; k < 80; k++) encoder_turn(sim, 1, ENC_STEP, ang);
    ep_sim_get_state(sim, st);
    float a_hi = ang[1];
    encoder_turn(sim, 1, ENC_STEP, ang);
    CHECK(st[EP_ST_POT0 + 1] == 1.0f && ang[1] != a_hi, "encoder clamps param at 1.0 (%.3f) but keeps spinning", st[EP_ST_POT0 + 1]);
    for (int k = 0; k < 80; k++) encoder_turn(sim, 1, -ENC_STEP, ang);
    ep_sim_get_state(sim, st);
    CHECK(st[EP_ST_POT0 + 1] == 0.0f, "encoder clamps param at 0.0 (%.3f)", st[EP_ST_POT0 + 1]);
    float a2 = ang[2];
    ep_sim_set_pot(sim, 2, 0.9f);
    CHECK(ang[2] == a2, "LCD touch slider does not move the encoder (angle %.3f)", ang[2]);
    ep_sim_get_state(sim, st);
    int fx = (int)roundf(st[EP_ST_EFFECT]);
    encoder_push_reset(sim, 2);
    ep_sim_get_state(sim, st);
    CHECK(fabsf(st[EP_ST_POT0 + 2] - DEFAULT_POTS[fx][2]) < 1e-4f && ang[2] == a2,
          "push encoder 3 resets %s to default %.2f (got %.2f), angle unchanged", ep_sim_pot_name(fx, 2), DEFAULT_POTS[fx][2], st[EP_ST_POT0 + 2]);

    /* Vox Morph XY pad mapping: dot position <-> parameters, 1:1 */
    {
        const int y0 = EP_LCD_STATUS_H, vph = EP_LCD_H - EP_LCD_STATUS_H - EP_LCD_POTBAR_H;
        const int px = 6, py = y0 + 4, pw = 148, phh = vph - 8;
        float p, fm;
        int cx = (int)lroundf((float)(px + 14) + 0.5f * (float)(pw - 28));
        int cy = (int)lroundf((float)(py + phh - 12) - 0.5f * (float)(phh - 32));
        bool in = vm_xy_map(cx, cy, &p, &fm);
        CHECK(in && fabsf(p - 0.5f) < 0.01f && fabsf(fm - 0.5f) < 0.01f, "XY pad centre (%d,%d) -> pitch %.3f formant %.3f", cx, cy, p, fm);
        vm_xy_map(px + 14, py + phh - 12, &p, &fm);
        CHECK(p == 0.0f && fm == 0.0f, "XY pad bottom-left dot spot -> pitch %.2f formant %.2f", p, fm);
        vm_xy_map(px + pw - 14, py + phh - 12 - (phh - 32), &p, &fm);
        CHECK(p == 1.0f && fm == 1.0f, "XY pad top-right dot spot -> pitch %.2f formant %.2f", p, fm);
        CHECK(!vm_xy_map(px + pw + 2, cy, NULL, NULL) && !vm_xy_map(cx, py + phh + 1, NULL, NULL), "XY pad ignores points outside the box");
        ep_sim_chain_set_mode(sim, true);
        ep_chain_state_t cs2;
        ep_sim_chain_get_state(sim, &cs2);
        for (int pos = 0; pos < EP_CHAIN_MAX_SLOTS; pos++) if (cs2.order[pos] == 6) ep_sim_chain_focus_slot(sim, pos);
        CHECK(vm_screen_visible(sim, false, false) && !vm_screen_visible(sim, true, false), "XY pad active only on the Vox Morph screen");
        vm_xy_apply(sim, px + 14 + 90, py + phh - 12 - 20);
        ep_sim_get_state(sim, st);
        CHECK(fabsf(st[EP_ST_POT0] - 90.0f / 120.0f) < 1e-4f && fabsf(st[EP_ST_POT0 + 1] - 20.0f / 66.0f) < 1e-4f,
              "XY drag updates both Pitch %.3f and Formant %.3f", st[EP_ST_POT0], st[EP_ST_POT0 + 1]);
    }
    /* LIVE IN conditioning: gate silences -70 dBFS hiss, passes a guitar-level tone, limiter caps peaks */
    {
        static float buf[4800];
        g_live.gate_env = 0.0f; g_live.gate_gain = 0.0f;
        for (int i = 0; i < 4800; i++) buf[i] = 0.0003f * sinf(2.0f * (float)EP_PI * 1000.0f * (float)i / 48000.0f);
        live_condition(buf, 4800);
        float pk = 0.0f; for (int i = 2400; i < 4800; i++) if (fabsf(buf[i]) > pk) pk = fabsf(buf[i]);
        CHECK(pk < 0.00003f, "LIVE IN gate: -70 dBFS hiss suppressed to %.6f", pk);
        g_live.gate_env = 0.0f; g_live.gate_gain = 0.0f;
        for (int i = 0; i < 4800; i++) buf[i] = 0.1f * sinf(2.0f * (float)EP_PI * 220.0f * (float)i / 48000.0f);
        live_condition(buf, 4800);
        pk = 0.0f; for (int i = 2400; i < 4800; i++) if (fabsf(buf[i]) > pk) pk = fabsf(buf[i]);
        CHECK(pk > 0.095f && pk < 0.101f, "LIVE IN gate: -20 dBFS guitar tone passes (peak %.4f)", pk);
        for (int i = 0; i < 4800; i++) buf[i] = 3.0f * sinf(2.0f * (float)EP_PI * 220.0f * (float)i / 48000.0f);
        live_condition(buf, 4800);
        pk = 0.0f; bool fin = true; for (int i = 0; i < 4800; i++) { if (fabsf(buf[i]) > pk) pk = fabsf(buf[i]); if (!isfinite(buf[i])) fin = false; }
        CHECK(fin && pk <= 1.0f && pk > 0.8f, "LIVE IN soft limiter: 3.0 peak limited to %.3f", pk);
        CHECK(pt_in_rect(R_LIVE.x + R_LIVE.w / 2, R_LIVE.y + R_LIVE.h / 2, R_LIVE) && R_LIVE.x > R_VOICE.x + R_VOICE.w && R_LIVE.x + R_LIVE.w < WIN_W,
              "LIVE IN button hitbox inside the bottom bar (%d..%d)", R_LIVE.x, R_LIVE.x + R_LIVE.w);
    }

    printf("SELF-TEST: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
#undef CHECK
}

/* ---------- Main Entrypoint ---------- */
int main(int argc, char **argv)
{
    const char *samples_dir = NULL;
    const char *shot_front = NULL;
    const char *shot_grid = NULL;
    const char *shot_chain_editor = NULL;
    const char *shot_chain_effect = NULL;
    bool self_test = false;
    bool list_inputs = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--samples-dir") == 0 && i + 1 < argc) {
            samples_dir = argv[++i];
        } else if (strcmp(argv[i], "--screenshot-front") == 0 && i + 1 < argc) {
            shot_front = argv[++i];
        } else if (strcmp(argv[i], "--screenshot-grid") == 0 && i + 1 < argc) {
            shot_grid = argv[++i];
        } else if (strcmp(argv[i], "--screenshot-chain-editor") == 0 && i + 1 < argc) {
            shot_chain_editor = argv[++i];
        } else if (strcmp(argv[i], "--screenshot-chain-effect") == 0 && i + 1 < argc) {
            shot_chain_effect = argv[++i];
        } else if (strcmp(argv[i], "--self-test") == 0) {
            self_test = true;
        } else if (strcmp(argv[i], "--list-audio-inputs") == 0) {
            list_inputs = true;
        }
    }

    if (list_inputs) {
        if (SDL_Init(SDL_INIT_AUDIO) != 0) { fprintf(stderr, "SDL_Init audio failed: %s\n", SDL_GetError()); return 1; }
        live_enumerate();
        printf("AUDIO INPUTS: %d\n", g_live.ndev);
        for (int i = 0; i < g_live.ndev; i++) printf("  [%d] %s\n", i, g_live.names[i]);
        SDL_Quit();
        return 0;
    }

    ep_sim_t *sim = ep_sim_create();
    if (!sim) {
        fprintf(stderr, "Failed to initialize esp-pedal DSP engine.\n");
        return 1;
    }

    ep_sample_bank_t bank;
    ep_samples_init(&bank);

    /* Scan sample directories dynamically (merged; repo and standalone bundle layouts) */
    scan_all_sample_dirs(&bank, samples_dir);
    fprintf(stderr, "esp-pedal sim: %d samples in bank\n", bank.count);

    if (bank.count > 0) {
        /* Default guitar DI: real_single_coil_riff.wav when present */
        int def = 0;
        for (int i = 0; i < bank.count; i++) {
            if (strstr(bank.names[i], "real_single_coil_riff") != NULL) { def = i; break; }
        }
        ep_samples_load_index(&bank, sim, def);
    } else {
        ep_samples_load_fallback_pluck(sim);
    }
    ep_sim_set_loop(sim, 1);
    if (self_test) {
        int rc = run_self_test(sim, &bank);
        ep_sim_destroy(sim);
        return rc;
    }
    /* Multi-FX chain mode: Overdrive + Echo ON, focus on Overdrive */
    ep_sim_chain_set_mode(sim, true);

    /* Headless PNG screenshot mode (runs with zero display server needed) */
    if (shot_front || shot_grid || shot_chain_editor || shot_chain_effect) {
        int rc = 0;
        if (shot_front) {
            if (!write_front_screenshot(sim, &bank, shot_front)) {
                fprintf(stderr, "Failed to write %s\n", shot_front);
                rc = 1;
            } else {
                printf("Wrote front screenshot: %s (%dx%d)\n", shot_front, WIN_W, WIN_H);
            }
        }
        if (shot_grid) {
            if (!write_6screens_grid(sim, shot_grid)) {
                fprintf(stderr, "Failed to write %s\n", shot_grid);
                rc = 1;
            } else {
                printf("Wrote 6-screens grid: %s\n", shot_grid);
            }
        }
        if (shot_chain_editor) {
            if (!write_chain_screenshot(sim, &bank, shot_chain_editor, true)) {
                fprintf(stderr, "Failed to write %s\n", shot_chain_editor);
                rc = 1;
            } else {
                printf("Wrote chain editor screenshot: %s (%dx%d)\n", shot_chain_editor, WIN_W, WIN_H);
            }
        }
        if (shot_chain_effect) {
            if (!write_chain_screenshot(sim, &bank, shot_chain_effect, false)) {
                fprintf(stderr, "Failed to write %s\n", shot_chain_effect);
                rc = 1;
            } else {
                printf("Wrote chain effect screenshot: %s (%dx%d)\n", shot_chain_effect, WIN_W, WIN_H);
            }
        }
        ep_sim_destroy(sim);
        return rc;
    }

    /* Interactive SDL2 Desktop Application */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        ep_sim_destroy(sim);
        return 1;
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_Window *win = SDL_CreateWindow(
        "esp-pedal Simulator (148x106 mm | 3.49\" panoramic 640x172 | 24-LED bar | C11 DSP)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        WIN_W, WIN_H,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI
    );
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        ep_sim_destroy(sim);
        return 1;
    }

    zoom_mode_t zoom_mode = ZOOM_FIT;
    bool is_fullscreen = false;
    SDL_SetWindowMinimumSize(win, 720, 552);
    apply_window_scale(win, zoom_mode);

    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_RenderSetLogicalSize(ren, WIN_W, WIN_H);

    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, WIN_W, WIN_H);

    /* Open low-latency 48 kHz stereo float32 audio stream */
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = EP_SAMPLE_RATE;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 256; /* ~5.3 ms latency at 48 kHz */
    want.callback = audio_callback;
    want.userdata = sim;

    SDL_AudioDeviceID adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (adev != 0) {
        SDL_PauseAudioDevice(adev, 0);
    } else {
        fprintf(stderr, "Warning: SDL_OpenAudioDevice failed (%s); running muted.\n", SDL_GetError());
    }

    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);

    ep_gfx_t lcd_g, win_g;
    ep_gfx_init(&lcd_g, g_lcd_buf, EP_LCD_W, EP_LCD_H);
    ep_gfx_init(&win_g, g_win_buf, WIN_W, WIN_H);

    ep_lcd_frame_t frame;
    memset(&frame, 0, sizeof(frame));

    int drag_knob = -1;          /* encoder currently held (-1 = none) */
    int enc_down_x = 0, enc_down_y = 0;
    int enc_last_x = 0, enc_last_y = 0;
    bool enc_moved = false;      /* moved >= ENC_CLICK_PX since press -> a turn, not a push */
    bool enc_circular = false;   /* drag mode chosen once, when the turn starts */
    float enc_angle[3] = { 0.0f, 0.0f, 0.0f };   /* each encoder's own endless rotation */
    uint32_t enc_press_until[3] = { 0, 0, 0 };
    int pressed_fs = -1;
    int drag_potbar = -1;   /* LCD bottom parameter bar being dragged as a slider (-1 = none) */
    bool drag_xy = false;   /* Vox Morph XY pad being dragged */
    char toast[96] = "";
    uint32_t toast_until = 0;
    int shot_counter = 1;
    bool chain_editor = false;
    int  chain_page = -1;     /* -1 = follow the focused effect's page */
    bool picker_open = false;
    int  last_focus_pos = -1;

    uint32_t t0 = SDL_GetTicks();
    bool running = true;
    g_trace = getenv("EP_SIM_TRACE") != NULL;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_DROPFILE) {
                char *dropped = ev.drop.file;
                if (dropped) {
                    if (ep_samples_load_file(&bank, sim, dropped)) {
                        ep_sim_set_playing(sim, 1);
                        snprintf(toast, sizeof(toast), "Loaded: %.48s", ep_samples_current_name(&bank));
                        toast_until = SDL_GetTicks() + 3000;
                    } else {
                        snprintf(toast, sizeof(toast), "Failed to load WAV");
                        toast_until = SDL_GetTicks() + 3000;
                    }
                    SDL_free(dropped);
                }
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                float st[EP_SIM_STATE_FLOATS];
                ep_sim_get_state(sim, st);
                switch (ev.key.keysym.sym) {
                    case SDLK_SPACE:
                        ep_sim_set_playing(sim, st[EP_ST_PLAYING] > 0.5f ? 0 : 1);
                        break;
                    case SDLK_b:
                        ep_sim_set_bypass(sim, st[EP_ST_BYPASS] > 0.5f ? 0 : 1);
                        break;
                    case SDLK_l:
                        ep_sim_set_led_mode(sim, -1);
                        break;
                    case SDLK_LEFT:
                        if (picker_open) {
                            ep_sim_chain_focus_step(sim, -1);
                        } else if (SDL_GetModState() & KMOD_SHIFT) {
                            { int fp = focus_page(sim); chain_page = (fp + EP_NAV_PAGES - 1) % EP_NAV_PAGES; }
                        } else {
                            ep_sim_chain_focus_step(sim, -1);
                        }
                        break;
                    case SDLK_RIGHT:
                        if (SDL_GetModState() & KMOD_SHIFT) {
                            { int fp = focus_page(sim); chain_page = (fp + 1) % EP_NAV_PAGES; }
                        } else {
                            ep_sim_chain_focus_step(sim, 1);
                        }
                        break;
                    case SDLK_UP:
                    case SDLK_DOWN: {
                        ep_chain_state_t cs;
                        ep_sim_chain_get_state(sim, &cs);
                        int np = cs.focus_pos + (ev.key.keysym.sym == SDLK_DOWN ? 6 : -6);
                        if (np < 0) np = 0;
                        if (np >= EP_CHAIN_MAX_SLOTS) np = EP_CHAIN_MAX_SLOTS - 1;
                        ep_sim_chain_focus_slot(sim, np);
                        break;
                    }
                    case SDLK_TAB:
                    case SDLK_p:
                        picker_open = !picker_open;
                        break;
                    case SDLK_RETURN:
                    case SDLK_KP_ENTER:
                        if (picker_open) picker_open = false;
                        else chain_editor = !chain_editor;
                        break;
                    case SDLK_PAGEDOWN:
                        chain_page = (current_page(sim, chain_page) + 1) % EP_NAV_PAGES;
                        break;
                    case SDLK_PAGEUP:
                        chain_page = (current_page(sim, chain_page) + EP_NAV_PAGES - 1) % EP_NAV_PAGES;
                        break;
                    case SDLK_c:
                        chain_editor = !chain_editor;
                        picker_open = false;
                        break;
                    case SDLK_e:
                    case SDLK_ESCAPE:
                        if (picker_open) picker_open = false;
                        else if (chain_editor) chain_editor = false;
                        else if (ev.key.keysym.sym == SDLK_ESCAPE) running = false;
                        break;
                    case SDLK_q:   /* left footswitch: NEXT FX (loops through all 17) */
                        ep_sim_chain_focus_step(sim, +1);
                        chain_page = -1;
                        ep_sim_status_text(sim, toast, (int)sizeof(toast));
                        toast_until = SDL_GetTicks() + 2200;
                        break;
                    case SDLK_r:   /* right footswitch: FX ON/OFF for the selected effect */
                    case SDLK_w: {
                        ep_chain_state_t cs;
                        ep_sim_chain_get_state(sim, &cs);
                        ep_sim_chain_toggle_slot(sim, cs.focus_pos);
                        ep_sim_status_text(sim, toast, (int)sizeof(toast));
                        toast_until = SDL_GetTicks() + 2200;
                        break;
                    }
                    case SDLK_v: {
                        if (select_next_voice(&bank, sim) >= 0) {
                            snprintf(toast, sizeof(toast), "Voice loop: %s", sample_label(ep_samples_current_name(&bank)));
                        } else {
                            snprintf(toast, sizeof(toast), "No voice samples found");
                        }
                        toast_until = SDL_GetTicks() + 2500;
                        break;
                    }
                    case SDLK_LEFTBRACKET:
                        if (g_live.active) { live_cycle_device(-1, toast, sizeof(toast)); toast_until = SDL_GetTicks() + 2500; }
                        else if (bank.count > 0) switch_sample_keep_playing(&bank, sim, bank.current - 1);
                        break;
                    case SDLK_RIGHTBRACKET:
                        if (g_live.active) { live_cycle_device(+1, toast, sizeof(toast)); toast_until = SDL_GetTicks() + 2500; }
                        else if (bank.count > 0) switch_sample_keep_playing(&bank, sim, bank.current + 1);
                        break;
                    case SDLK_m:
                    case SDLK_i:
                        live_toggle(toast, sizeof(toast));
                        toast_until = SDL_GetTicks() + 2500;
                        break;
                    case SDLK_0:
                        zoom_mode = ZOOM_FIT; is_fullscreen = false;
                        apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_1:
                        zoom_mode = ZOOM_1_1_MM; is_fullscreen = false;
                        apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_2:
                        zoom_mode = ZOOM_100; is_fullscreen = false;
                        apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_3:
                        zoom_mode = ZOOM_125; is_fullscreen = false;
                        apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_4:
                        zoom_mode = ZOOM_150; is_fullscreen = false;
                        apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_EQUALS:
                    case SDLK_PLUS:
                    case SDLK_KP_PLUS:
                        is_fullscreen = false;
                        zoom_mode = (zoom_mode_t)((zoom_mode + 1) % ZOOM_COUNT);
                        apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_MINUS:
                    case SDLK_KP_MINUS:
                        is_fullscreen = false;
                        zoom_mode = (zoom_mode_t)((zoom_mode + ZOOM_COUNT - 1) % ZOOM_COUNT);
                        apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_f:
                        is_fullscreen = !is_fullscreen;
                        SDL_SetWindowFullscreen(win, is_fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                        if (!is_fullscreen) apply_window_scale(win, zoom_mode);
                        break;
                    case SDLK_s: {   /* SOLO audition of the selected effect (PNG button / P still saves screenshots) */
                        bool so = !ep_sim_chain_get_solo(sim);
                        ep_sim_chain_set_solo(sim, so);
                        ep_chain_state_t cs;
                        ep_sim_chain_get_state(sim, &cs);
                        snprintf(toast, sizeof(toast), so ? "SOLO: %s only" : "SOLO off: chain restored",
                                 ep_sim_effect_name(cs.focus_effect));
                        toast_until = SDL_GetTicks() + 1800;
                        break;
                    }
                    default:
                        break;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int mx = ev.button.x, my = ev.button.y;
                float st[EP_SIM_STATE_FLOATS];
                (void)0; /* fx read below where needed */
                ep_sim_get_state(sim, st);

                /* Vox Morph PITCH/FMT XY pad: click/drag sets Pitch (X) + Formant (Y) */
                if (mx >= LCD_X && mx < LCD_X + EP_LCD_W && my >= LCD_Y && my < LCD_Y + EP_LCD_H &&
                    vm_screen_visible(sim, chain_editor, picker_open) &&
                    vm_xy_map(mx - LCD_X, my - LCD_Y, NULL, NULL)) {
                    drag_xy = true;
                    vm_xy_apply(sim, mx - LCD_X, my - LCD_Y);
                }
                /* Bottom LCD parameter bars: click/drag directly on a bar = slider */
                {
                    float pv = 0.0f;
                    int pp = drag_xy ? -1 : potbar_slider_hit(mx - LCD_X, my - LCD_Y, &pv);
                    if (pp >= 0) {
                        drag_potbar = pp;
                        ep_sim_set_pot(sim, pp, pv);
                    }
                }
                /* Touchscreen hits on the LCD (coordinates are logical window pixels) */
                if (drag_potbar < 0 && !drag_xy && mx >= LCD_X && mx < LCD_X + EP_LCD_W && my >= LCD_Y && my < LCD_Y + EP_LCD_H) {
                    ep_lcd_frame_t hf;
                    memset(&hf, 0, sizeof(hf));
                    /* capture the real chain state: the page used to be derived from
                     * focus_pos, which was 0 in a zeroed frame, so clicks on pages 2/3
                     * hit the slot with the same column on page 1 */
                    ep_lcd_capture_frame(sim, &hf, 0.0f);
                    hf.chain_editor = chain_editor;
                    hf.chain_page = chain_page;
                    hf.picker_open = picker_open;
                    hf.solo = ep_sim_chain_get_solo(sim);
                    int idx = -1;
                    ep_lcd_hit_kind_t hit = ep_lcd_hit_test(&hf, mx - LCD_X, my - LCD_Y, &idx);
                    switch (hit) {
                        case EP_LCD_HIT_PILL: {
                            /* 1st tap selects the effect; tapping the pill that is
                             * ALREADY selected toggles that effect ON/OFF. */
                            ep_chain_state_t cs;
                            ep_sim_chain_get_state(sim, &cs);
                            if (idx == cs.focus_pos && !picker_open) {
                                ep_sim_chain_toggle_slot(sim, idx);
                                ep_sim_chain_get_state(sim, &cs);
                                snprintf(toast, sizeof(toast), "%s: %s", ep_sim_effect_name(cs.order[idx]),
                                         cs.enabled[idx] ? "ON" : "OFF");
                                toast_until = SDL_GetTicks() + 1500;
                            } else {
                                ep_sim_chain_focus_slot(sim, idx);
                            }
                            picker_open = false;
                            break;
                        }
                        case EP_LCD_HIT_CHAIN_BTN:
                            if (picker_open) picker_open = false;
                            else chain_editor = !chain_editor;
                            break;
                        case EP_LCD_HIT_SEL_TOGGLE: {
                            ep_chain_state_t cs;
                            ep_sim_chain_get_state(sim, &cs);
                            ep_sim_chain_toggle_slot(sim, cs.focus_pos);
                            break;
                        }
                        case EP_LCD_HIT_SOLO: {
                            bool so = !ep_sim_chain_get_solo(sim);
                            ep_sim_chain_set_solo(sim, so);
                            ep_chain_state_t cs;
                            ep_sim_chain_get_state(sim, &cs);
                            snprintf(toast, sizeof(toast), so ? "SOLO: %s only" : "SOLO off: chain restored",
                                     ep_sim_effect_name(cs.focus_effect));
                            toast_until = SDL_GetTicks() + 1800;
                            break;
                        }
                        case EP_LCD_HIT_MASTER:
                            ep_sim_set_bypass(sim, st[EP_ST_BYPASS] > 0.5f ? 0 : 1);
                            break;
                        case EP_LCD_HIT_NAME:
                            picker_open = !picker_open;
                            break;
                        case EP_LCD_HIT_PICK_FX:
                            ep_sim_chain_focus_slot(sim, idx);
                            picker_open = false;
                            chain_editor = false;   /* jump straight to the effect screen */
                            chain_page = -1;
                            break;
                        case EP_LCD_HIT_PAGE_PREV:
                            chain_page = (current_page(sim, chain_page) + EP_NAV_PAGES - 1) % EP_NAV_PAGES;
                            break;
                        case EP_LCD_HIT_PAGE_NEXT:
                            chain_page = (current_page(sim, chain_page) + 1) % EP_NAV_PAGES;
                            break;
                        case EP_LCD_HIT_PAGE_TAB:
                            chain_page = idx;
                            break;
                        case EP_LCD_HIT_SLOT_SELECT:
                            ep_sim_chain_focus_slot(sim, idx);
                            if (ev.button.clicks >= 2) chain_editor = false;
                            break;
                        case EP_LCD_HIT_SLOT_TOGGLE:
                            ep_sim_chain_toggle_slot(sim, idx);
                            break;
                        case EP_LCD_HIT_SLOT_LEFT:
                        case EP_LCD_HIT_SLOT_RIGHT: {
                            int np = ep_sim_chain_move_slot(sim, idx, hit == EP_LCD_HIT_SLOT_LEFT ? -1 : 1);
                            ep_sim_chain_focus_slot(sim, np);  /* follow the moved effect */
                            chain_page = np / 6;               /* ...even across a page boundary */
                            break;
                        }
                        case EP_LCD_HIT_SLOT_EDIT:
                            ep_sim_chain_focus_slot(sim, idx);
                            chain_editor = false;
                            chain_page = -1;
                            break;
                        case EP_LCD_HIT_NONE:
                        default:
                            break;
                    }
                }
                /* Check LED MODE physical button */
                rect_i_t r_led = { BTN_LED_X, BTN_LED_Y, BTN_LED_W, BTN_LED_H };
                if (pt_in_rect(mx, my, r_led)) {
                    ep_sim_set_led_mode(sim, -1);
                }
                /* Check 3 EC11 endless encoders: press starts a (possible) turn;
                 * a release without movement (< 4 px) is a push = reset parameter. */
                for (int k = 0; k < 3; k++) {
                    if (pt_in_circle(mx, my, KNOB_X[k], KNOB_Y, KNOB_R + 6)) {
                        drag_knob = k;
                        enc_down_x = enc_last_x = mx;
                        enc_down_y = enc_last_y = my;
                        enc_moved = false;
                        enc_circular = false;
                        enc_press_until[k] = 0;
                    }
                }
                /* Check 3 footswitches */
                for (int fs = 0; fs < 3; fs++) {
                    if (pt_in_circle(mx, my, FS_X[fs], FS_Y, 58)) {
                        pressed_fs = fs;
                        if (fs == 0) {
                            ep_sim_chain_focus_step(sim, +1);   /* NEXT FX: loops through all 17 */
                            chain_page = -1;
                        } else if (fs == 1) {
                            ep_sim_set_bypass(sim, st[EP_ST_BYPASS] > 0.5f ? 0 : 1);
                        } else if (fs == 2) {
                            ep_chain_state_t cs;                /* FX ON/OFF: toggle selected effect */
                            ep_sim_chain_get_state(sim, &cs);
                            ep_sim_chain_toggle_slot(sim, cs.focus_pos);
                            ep_sim_chain_get_state(sim, &cs);
                            snprintf(toast, sizeof(toast), "%s: %s", ep_sim_effect_name(cs.focus_effect),
                                     cs.enabled[cs.focus_pos] ? "ON" : "OFF");
                            toast_until = SDL_GetTicks() + 1800;
                        }
                    }
                }
                /* Check transport bar buttons */
                if (pt_in_rect(mx, my, R_PLAY)) {
                    ep_sim_set_playing(sim, st[EP_ST_PLAYING] > 0.5f ? 0 : 1);
                } else if (pt_in_rect(mx, my, R_LOOP)) {
                    ep_sim_set_loop(sim, st[EP_ST_LOOP] > 0.5f ? 0 : 1);
                } else if (pt_in_rect(mx, my, R_LIVE)) {
                    live_toggle(toast, sizeof(toast));
                    toast_until = SDL_GetTicks() + 2500;
                } else if (pt_in_rect(mx, my, R_SPREV) && g_live.active) {
                    live_cycle_device(-1, toast, sizeof(toast));
                    toast_until = SDL_GetTicks() + 2500;
                } else if (pt_in_rect(mx, my, R_SNEXT) && g_live.active) {
                    live_cycle_device(+1, toast, sizeof(toast));
                    toast_until = SDL_GetTicks() + 2500;
                } else if (pt_in_rect(mx, my, R_SPREV) && bank.count > 0) {
                    switch_sample_keep_playing(&bank, sim, bank.current - 1);
                } else if (pt_in_rect(mx, my, R_VOICE)) {
                    if (select_next_voice(&bank, sim) >= 0) {
                        snprintf(toast, sizeof(toast), "Voice loop: %s", sample_label(ep_samples_current_name(&bank)));
                    } else {
                        snprintf(toast, sizeof(toast), "No voice samples found");
                    }
                    toast_until = SDL_GetTicks() + 2500;
                } else if (pt_in_rect(mx, my, R_SNEXT) && bank.count > 0) {
                    switch_sample_keep_playing(&bank, sim, bank.current + 1);
                } else if (pt_in_rect(mx, my, R_ZOOM)) {
                    is_fullscreen = false;
                    zoom_mode = (zoom_mode_t)((zoom_mode + 1) % ZOOM_COUNT);
                    apply_window_scale(win, zoom_mode);
                } else if (pt_in_rect(mx, my, R_FULL)) {
                    is_fullscreen = !is_fullscreen;
                    SDL_SetWindowFullscreen(win, is_fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                    if (!is_fullscreen) apply_window_scale(win, zoom_mode);
                } else if (pt_in_rect(mx, my, R_SHOT)) {
                    char fname[64];
                    snprintf(fname, sizeof(fname), "esp_pedal_shot_%02d.png", shot_counter++);
                    if (save_png_argb8888(fname, g_win_buf, WIN_W, WIN_H)) {
                        snprintf(toast, sizeof(toast), "Saved %s", fname);
                    }
                    toast_until = SDL_GetTicks() + 3000;
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                if (drag_knob >= 0) {
                    int k = drag_knob;
                    int ddx = ev.button.x - enc_down_x, ddy = ev.button.y - enc_down_y;
                    if (!enc_moved && ddx * ddx + ddy * ddy < ENC_CLICK_PX * ENC_CLICK_PX) {
                        encoder_push_reset(sim, k);
                        float st[EP_SIM_STATE_FLOATS];
                        ep_sim_get_state(sim, st);
                        int fx = (int)roundf(st[EP_ST_EFFECT]);
                        const char *pn = ep_sim_pot_name(fx, k);
                        char up[32];
                        size_t n = 0;
                        for (; pn && pn[n] && n < sizeof(up) - 1; n++) up[n] = (char)toupper((unsigned char)pn[n]);
                        up[n] = '\0';
                        snprintf(toast, sizeof(toast), "RESET %s", up);
                        toast_until = SDL_GetTicks() + 1400;
                        enc_press_until[k] = SDL_GetTicks() + 160;   /* brief click-down animation */
                    }

                }
                drag_knob = -1;
                pressed_fs = -1;
                drag_potbar = -1;
                drag_xy = false;
            } else if (ev.type == SDL_MOUSEMOTION && drag_xy) {
                vm_xy_apply(sim, ev.motion.x - LCD_X, ev.motion.y - LCD_Y);
            } else if (ev.type == SDL_MOUSEMOTION && drag_potbar >= 0) {
                float pv = 0.0f;
                int lx = ev.motion.x - LCD_X;
                ep_rect_t col = ep_ui_pot_bar_column(drag_potbar);
                int bx = col.x + 8, bw = col.w - 16;
                pv = (float)(lx - (bx + 2)) / (float)(bw - 4);
                if (pv < 0.0f) pv = 0.0f;
                if (pv > 1.0f) pv = 1.0f;
                ep_sim_set_pot(sim, drag_potbar, pv);   /* updates DSP only; encoders never move by themselves */
            } else if (ev.type == SDL_MOUSEMOTION && drag_knob >= 0) {
                int k = drag_knob;
                int mx = ev.motion.x, my = ev.motion.y;
                int ddx = mx - enc_down_x, ddy = my - enc_down_y;
                if (!enc_moved && ddx * ddx + ddy * ddy >= ENC_CLICK_PX * ENC_CLICK_PX) {
                    enc_moved = true;
                    /* grabbed on the cap away from the centre -> circular drag; near centre -> vertical */
                    float gx = (float)(enc_down_x - KNOB_X[k]), gy = (float)(enc_down_y - KNOB_Y);
                    enc_circular = hypotf(gx, gy) > 18.0f;
                    enc_last_x = enc_down_x;
                    enc_last_y = enc_down_y;
                }
                if (enc_moved) {
                    float delta = 0.0f;
                    float r0x = (float)(enc_last_x - KNOB_X[k]), r0y = (float)(enc_last_y - KNOB_Y);
                    float r1x = (float)(mx - KNOB_X[k]), r1y = (float)(my - KNOB_Y);
                    if (enc_circular && hypotf(r1x, r1y) > 6.0f && hypotf(r0x, r0y) > 6.0f) {
                        /* circular drag around the cap: follow the finger */
                        float da = atan2f(r1y, r1x) - atan2f(r0y, r0x);
                        while (da > (float)EP_PI) da -= (float)(2.0 * EP_PI);
                        while (da < -(float)EP_PI) da += (float)(2.0 * EP_PI);
                        delta = da / ENC_RAD_PER_UNIT;
                    } else {
                        /* vertical drag (grabbed near the centre): up = increase */
                        delta = (float)(enc_last_y - my) / ENC_DRAG_PX;
                    }
                    encoder_turn(sim, k, delta, enc_angle);
                }
                enc_last_x = mx;
                enc_last_y = my;
            } else if (ev.type == SDL_MOUSEWHEEL) {
                int mx = 0, my = 0;
                SDL_GetMouseState(&mx, &my);
                float lx = 0.0f, ly = 0.0f;
                SDL_RenderWindowToLogical(ren, mx, my, &lx, &ly);
                float st[EP_SIM_STATE_FLOATS];
                ep_sim_get_state(sim, st);
                bool wheel_used = false;
                for (int k = 0; k < 3; k++) {
                    if (pt_in_circle((int)lx, (int)ly, KNOB_X[k], KNOB_Y, KNOB_R + 12)) {
                        wheel_used = true;
                        int wy = ev.wheel.y;
                        if (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) wy = -wy;
                        encoder_turn(sim, k, (float)wy * ENC_STEP, enc_angle);
                    }
                }
                if (!wheel_used && lx >= LCD_X && lx < LCD_X + EP_LCD_W && ly >= LCD_Y && ly < LCD_Y + EP_LCD_H && ev.wheel.y != 0) {
                    int dir = ev.wheel.y > 0 ? -1 : 1;
                    if (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) dir = -dir;
                    if (!picker_open && ly - LCD_Y < EP_LCD_STATUS_H && (SDL_GetModState() & KMOD_SHIFT) == 0 && chain_editor) {
                        chain_page = (current_page(sim, chain_page) + dir + EP_NAV_PAGES) % EP_NAV_PAGES;
                    } else {
                        ep_sim_chain_focus_step(sim, dir);
                        chain_page = -1;
                    }
                }
            }
        }

        /* any focus change (keys, footswitches, clicks) brings the view back to the focused page */
        {
            ep_chain_state_t cs;
            ep_sim_chain_get_state(sim, &cs);
            if (last_focus_pos >= 0 && cs.focus_pos != last_focus_pos) chain_page = -1;
            last_focus_pos = cs.focus_pos;
        }

        uint32_t now = SDL_GetTicks();
        float elapsed = (float)(now - t0) * 0.001f;
        bool enc_draw_pressed[3];
        for (int k = 0; k < 3; k++)
            enc_draw_pressed[k] = (drag_knob == k && !enc_moved) || now < enc_press_until[k];
        const char *active_toast = (now < toast_until) ? toast : NULL;

        ep_lcd_capture_frame(sim, &frame, elapsed);
        frame.chain_editor = chain_editor;
        frame.chain_page = chain_page;
        frame.picker_open = picker_open;
        frame.solo = ep_sim_chain_get_solo(sim);
        ep_lcd_render(&lcd_g, &frame);
        trace_state(sim, &bank, "frame", enc_angle);
        render_chassis(&win_g, &frame, &bank, drag_knob, pressed_fs, zoom_mode, is_fullscreen, active_toast,
                       enc_angle, enc_draw_pressed);

        SDL_UpdateTexture(tex, NULL, g_win_buf, WIN_W * (int)sizeof(uint32_t));
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
    }

    if (adev != 0) SDL_CloseAudioDevice(adev);
    live_stop();
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    ep_sim_destroy(sim);
    return 0;
}
