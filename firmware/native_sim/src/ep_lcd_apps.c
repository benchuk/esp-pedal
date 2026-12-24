/**
 * @file ep_lcd_apps.c
 * @brief 6 completely distinct, custom-programmed real-time audio-reactive
 *        effect screens rendered to the 3.49" panoramic 640x172 AXS15231B
 *        framebuffer (SDK 1.2: status 24 px + app viewport 640x106 + pot bar 42 px).
 *        All primary UI text uses scale >= 2 (14 px = 1.84 mm physical height)
 *        for comfortable real-world readability on a guitar pedalboard.
 * License: MIT
 */
#include "ep_lcd_apps.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static void draw_chain_status_strip(ep_gfx_t *g, const ep_lcd_frame_t *f);
static void draw_effect_picker(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp);
static void draw_chain_editor(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp);

static inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* App accent colours for the OS/SDK bottom potentiometer bar */
static const uint32_t APP_ACCENT[EP_SIM_NUM_EFFECTS] = {
    0xFFB454u, /* 0 Overdrive: warm vintage amber */
    0xFF3347u, /* 1 Fuzz: brutalist crimson */
    0xD866FFu, /* 2 Octave Fuzz: neon magenta */
    0x4EE0C0u, /* 3 Echo: analog tape teal */
    0x52F08Cu, /* 4 Flanger: radar phosphor green */
    0xF2C14Eu, /* 5 Optical Vibe: 60s gold bulb */
    0xFF42D8u, /* 6 Vox Morph: neon magenta */
    0xFFE135u, /* 7 Asym Drive: yellow */
    0x3AE868u, /* 8 Mid Drive: emerald green */
    0x4CC9FFu, /* 9 Analog Chorus: sky blue */
    0x2CE078u, /* 10 Opto Tremolo: forest green */
    0xC490FFu, /* 11 4D Spatial: lavender */
    0x58B4FFu, /* 12 Poly Overtone: ice blue */
    0xF5C451u, /* 13 Auto Wah: gold */
    0x7CFF3Au, /* 14 Phase Shifter: lime green */
    0x38E0FFu, /* 15 Pitch Vibrato: cyan-teal */
    0xF2D49Bu, /* 16 Rotary Cab: cream/gold */
};

void ep_lcd_capture_frame(ep_sim_t *sim, ep_lcd_frame_t *f, float time_sec)
{
    f->time_sec = time_sec;
    ep_sim_get_state(sim, f->state);
    ep_sim_get_scope(sim, 0, f->scope_in, EP_SIM_SCOPE_LEN);
    ep_sim_get_scope(sim, 1, f->scope_out, EP_SIM_SCOPE_LEN);
    ep_sim_get_spectrum(sim, f->spec_db, EP_LCD_SPEC_BANDS);
    ep_sim_tuner_note(sim, f->tuner_note, (int)sizeof(f->tuner_note));
    for (int i = 0; i < EP_NUM_POTS; i++) {
        ep_sim_format_pot(sim, i, f->pot_val[i], (int)sizeof(f->pot_val[i]));
    }
    ep_sim_chain_get_state(sim, &f->chain);
    for (int e = 0; e < EP_SIM_NUM_EFFECTS; e++)
        for (int i = 0; i < 3; i++) f->fx_pots[e][i] = ep_sim_get_effect_pot(sim, e, i);

    float rms_db = f->state[EP_ST_RMS_DB];
    float norm_lvl = clampf((rms_db + 54.0f) / 54.0f, 0.0f, 1.0f);
    float pk = 0.0f;
    for (int i = 0; i < EP_SIM_SCOPE_LEN; i++) {
        float a = fabsf(f->scope_out[i]);
        if (a > pk) pk = a;
    }
    float target = fmaxf(norm_lvl, clampf(pk * 1.15f, 0.0f, 1.0f));
    f->smooth_level = f->smooth_level * 0.65f + target * 0.35f;
}

static void draw_scope_trace(ep_gfx_t *g, const float *buf, int n,
                             int x, int y, int w, int h,
                             float gain, uint32_t col, float thickness, uint8_t alpha)
{
    if (n < 2 || w < 2) return;
    float mid = (float)y + (float)h * 0.5f;
    float amp = (float)h * 0.44f * gain;
    float px = (float)x;
    float py = mid - clampf(buf[0] * amp, -(float)h * 0.48f, (float)h * 0.48f);
    int step = (n > w) ? (n / w) : 1;
    if (step < 1) step = 1;
    for (int i = step; i < n; i += step) {
        float nx = (float)x + ((float)i / (float)(n - 1)) * (float)(w - 1);
        float ny = mid - clampf(buf[i] * amp, -(float)h * 0.48f, (float)h * 0.48f);
        ep_gfx_thick_line(g, px, py, nx, ny, thickness, col, alpha);
        px = nx;
        py = ny;
    }
}

/* Framed readout tile: caption on top, large value below. */
static void draw_tile(ep_gfx_t *g, int x, int y, int w, int h,
                      const char *caption, const char *value, int vscale,
                      uint32_t bg, uint32_t border, uint32_t cap_col, uint32_t val_col)
{
    ep_gfx_round_rect(g, x, y, w, h, 4, bg, border, 1);
    ep_gfx_text(g, x + 6, y + 3, caption, cap_col, 1);
    ep_gfx_text(g, x + 6, y + 13, value, val_col, vscale >= 2 ? 2 : 1);
}

/* =========================================================================
 * APP 0: OVERDRIVE - Vintage Tube Amp: wide amber scope | V1/V2 tubes |
 *        soft-clip transfer curve + analog VU
 * ========================================================================= */
static void draw_tube(ep_gfx_t *g, int cx, int y, float glow, const char *tag)
{
    ep_gfx_round_rect(g, cx - 16, y, 32, 52, 13, 0x241B14u, 0x6E563Eu, 1);
    ep_gfx_fill_rect(g, cx - 8, y + 12, 16, 28, 0x3A2E25u);
    ep_gfx_hline(g, cx - 10, y + 17, 20, 0x5C4B3Du);
    ep_gfx_hline(g, cx - 10, y + 29, 20, 0x5C4B3Du);
    uint8_t ga = (uint8_t)clampf(70.0f + glow * 175.0f, 0.0f, 255.0f);
    ep_gfx_radial_glow(g, (float)cx, (float)(y + 27), 22.0f, 0xFF7B1Cu, ga);
    ep_gfx_fill_rect(g, cx - 2, y + 14, 4, 23, ep_rgb_mix(0x883810u, 0xFFE294u, clampf(glow, 0.0f, 1.0f)));
    ep_gfx_fill_rect(g, cx - 13, y + 48, 26, 6, 0x7A6A58u);
    ep_gfx_text_center(g, cx, y + 57, tag, 0xE8C99Cu, 2);
}

static void render_overdrive(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float drive = f->state[EP_ST_POT0];
    float tone  = f->state[EP_ST_POT1];
    float lvl   = f->smooth_level;
    const int y0 = vp.y;
    const int ph = vp.h - 8; /* 98 px */

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x26190Fu, 0x140D08u);

    /* ---- Left: wide amber oscilloscope (320 px) ---- */
    int sx = 6, sy = y0 + 4, sw = 320, sh = ph;
    ep_gfx_round_rect(g, sx, sy, sw, sh, 6, 0x120E09u, 0x6B4D30u, 1);
    for (int i = 1; i < 4; i++) ep_gfx_hline(g, sx + 2, sy + (sh * i) / 4, sw - 4, 0x291E13u);
    for (int i = 1; i < 8; i++) ep_gfx_vline(g, sx + (sw * i) / 8, sy + 2, sh - 4, 0x291E13u);
    ep_gfx_hline(g, sx + 2, sy + sh / 2, sw - 4, 0x3D2D1Cu);
    ep_gfx_set_clip(g, sx + 2, sy + 2, sw - 4, sh - 4);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 2, sy + 2, sw - 4, sh - 4, 1.35f, 0xFF9020u, 3.2f, 70);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 2, sy + 2, sw - 4, sh - 4, 1.35f, 0xFFD078u, 1.5f, 255);
    ep_gfx_reset_clip(g);
    ep_gfx_fill_rect_a(g, sx + 4, sy + 4, 180, 18, 0x120E09u, 210);
    ep_gfx_text(g, sx + 7, sy + 6, "TUBE OVERDRIVE", 0xF5D9A6u, 2);

    /* ---- Center: glowing V1 & V2 preamp tubes ---- */
    int tx = 332, ty = y0 + 4, tw = 118, th = ph;
    ep_gfx_round_rect(g, tx, ty, tw, th, 6, 0x1B120Bu, 0x6B4D30u, 1);
    ep_gfx_text_center(g, tx + tw / 2, ty + 4, "12AX7", 0xE8C99Cu, 2);
    float g1 = clampf(0.25f + drive * 0.45f + lvl * 0.45f, 0.0f, 1.0f);
    float g2 = clampf(0.20f + tone * 0.35f + lvl * 0.55f, 0.0f, 1.0f);
    draw_tube(g, tx + 32, ty + 22, g1, "V1");
    draw_tube(g, tx + 86, ty + 22, g2, "V2");

    /* ---- Right: soft-clip transfer curve + analog VU ---- */
    int cx = 456, cy = y0 + 4, cw = 86, ch = ph;
    ep_gfx_round_rect(g, cx, cy, cw, ch, 6, 0x18110Au, 0x5E442Cu, 1);
    ep_gfx_text_center(g, cx + cw / 2, cy + 4, "CLIP", 0xD8B98Cu, 2);
    int midy = cy + 56;
    ep_gfx_hline(g, cx + 6, midy, cw - 12, 0x38281Au);
    ep_gfx_vline(g, cx + cw / 2, cy + 22, ch - 28, 0x38281Au);
    float gain = 1.0f + drive * 9.0f;
    float px = (float)(cx + 8);
    float py = (float)midy - tanhf(-gain * 0.45f) * 32.0f;
    for (int i = 1; i <= 48; i++) {
        float u = -1.0f + 2.0f * ((float)i / 48.0f);
        float nx = (float)(cx + 8) + ((float)i / 48.0f) * (float)(cw - 16);
        float ny = (float)midy - tanhf(u * gain * 0.45f) * 32.0f;
        ep_gfx_thick_line(g, px, py, nx, ny, 1.7f, 0xFFB454u, 245);
        px = nx;
        py = ny;
    }

    int vx = 548, vy = y0 + 4, vw = 86, vh = ph;
    ep_gfx_round_rect(g, vx, vy, vw, vh, 6, 0xF2E2BEu, 0x6B4D30u, 1);
    ep_gfx_text_center(g, vx + vw / 2, vy + 4, "VU", 0x5A3F26u, 2);
    float vcx = (float)(vx + vw / 2);
    float vcy = (float)(vy + vh - 26);
    ep_gfx_arc(g, vcx, vcy, 36.0f, 1.5f, 215.0f, 305.0f, 0x2B2118u, 220);
    ep_gfx_arc(g, vcx, vcy, 36.0f, 2.6f, 305.0f, 325.0f, 0xCC2929u, 235);
    for (int i = 0; i <= 10; i++) {
        float a = (218.0f + (float)i * 10.4f) * (float)(EP_PI / 180.0);
        ep_gfx_line(g, vcx + cosf(a) * 36.0f, vcy + sinf(a) * 36.0f,
                    vcx + cosf(a) * 41.0f, vcy + sinf(a) * 41.0f,
                    (i >= 8) ? 0xCC2929u : 0x2B2118u, 220);
    }
    float vu_ang = (218.0f + clampf(lvl * 1.15f, 0.0f, 1.0f) * 104.0f) * (float)(EP_PI / 180.0);
    ep_gfx_thick_line(g, vcx, vcy, vcx + cosf(vu_ang) * 40.0f, vcy + sinf(vu_ang) * 40.0f, 1.8f, 0x1A120Bu, 255);
    ep_gfx_fill_circle(g, vcx, vcy, 4.5f, 0x2E2218u, 255);
    char db[16];
    snprintf(db, sizeof(db), "%+.0fdB", f->state[EP_ST_RMS_DB]);
    ep_gfx_text_center(g, vx + vw / 2, vy + vh - 17, db, 0x2A1A0Cu, 2);
}

/* =========================================================================
 * APP 1: FUZZ - Brutalist Black/Crimson/White Hard-Clip Cockpit
 * ========================================================================= */
static void render_fuzz(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float fuzz = f->state[EP_ST_POT0];
    float lvl  = f->smooth_level;
    const int y0 = vp.y;
    const int ph = vp.h - 8; /* 98 px */

    ep_gfx_fill_rect(g, vp.x, y0, vp.w, vp.h, 0x09090Cu);
    for (int gx = vp.x; gx < vp.x + vp.w; gx += 16) ep_gfx_vline(g, gx, y0, vp.h, 0x121218u);
    for (int gy = y0; gy < y0 + vp.h; gy += 16) ep_gfx_hline(g, vp.x, gy, vp.w, 0x121218u);

    /* Bold banner (scale 2 = 14 px) */
    ep_gfx_fill_rect(g, 6, y0 + 4, 164, 20, 0xFF2940u);
    ep_gfx_text(g, 12, y0 + 7, "SILICON FUZZ", 0x09090Cu, 2);
    ep_gfx_stroke_rect(g, 176, y0 + 4, 258, 20, 0xF2F2EEu);
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "CLIP %+d dB", (int)(-2.0f - fuzz * 14.0f));
    ep_gfx_text(g, 184, y0 + 7, hdr, 0xF2F2EEu, 2);

    /* Wide jagged hard-clip scope */
    int sx = 6, sy = y0 + 28, sw = 428, sh = ph - 24;
    ep_gfx_fill_rect(g, sx, sy, sw, sh, 0x050507u);
    ep_gfx_stroke_rect(g, sx, sy, sw, sh, 0xF2F2EEu);
    int rail_off = (int)((float)(sh / 2 - 6) * (1.0f - fuzz * 0.65f));
    int r_top = sy + sh / 2 - rail_off;
    int r_bot = sy + sh / 2 + rail_off;
    for (int dx = 4; dx < sw - 4; dx += 8) {
        ep_gfx_hline(g, sx + dx, r_top, 4, 0xFF2940u);
        ep_gfx_hline(g, sx + dx, r_bot, 4, 0xFF2940u);
    }
    ep_gfx_hline(g, sx + 2, sy + sh / 2, sw - 4, 0x262630u);
    ep_gfx_set_clip(g, sx + 2, sy + 2, sw - 4, sh - 4);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 2, sy + 2, sw - 4, sh - 4, 1.6f, 0xFF2940u, 3.0f, 110);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 2, sy + 2, sw - 4, sh - 4, 1.6f, 0xFFFFFFu, 1.5f, 255);
    ep_gfx_reset_clip(g);

    /* Right: harmonic bar spectrum */
    int bx = 440, by = y0 + 4, bw = 104, bh = ph;
    ep_gfx_fill_rect(g, bx, by, bw, bh, 0x050507u);
    ep_gfx_stroke_rect(g, bx, by, bw, bh, 0x383846u);
    ep_gfx_text_center(g, bx + bw / 2, by + 4, "HARM", 0xB8B8C8u, 2);
    int bars = 12;
    int col_w = (bw - 8) / bars;
    for (int i = 0; i < bars; i++) {
        int si = (i * EP_LCD_SPEC_BANDS) / bars;
        float n = clampf((f->spec_db[si] + 82.0f) / 76.0f, 0.0f, 1.0f);
        int h = (int)(n * (float)(bh - 24));
        int x0 = bx + 4 + i * col_w;
        uint32_t c = (n > 0.65f) ? 0xFF2940u : ((i % 2 == 0) ? 0xF2F2EEu : 0xA0A0B0u);
        if (h > 0) ep_gfx_fill_rect(g, x0, by + bh - 4 - h, col_w - 2, h, c);
    }

    /* Far right: high-contrast readout tiles */
    int rx = 550, rw = 84;
    char gstr[16], lstr[16];
    snprintf(gstr, sizeof(gstr), "%d%%", (int)roundf(fuzz * 100.0f));
    snprintf(lstr, sizeof(lstr), "%+.0fdB", f->state[EP_ST_RMS_DB]);
    draw_tile(g, rx, y0 + 4,  rw, 31, "GAIN", gstr, 2, 0x121218u, 0xFF2940u, 0xA0A0B0u, 0xFF2940u);
    draw_tile(g, rx, y0 + 38, rw, 31, "OUT",  lstr, 2, 0x121218u, 0xF2F2EEu, 0xA0A0B0u, 0xFFFFFFu);
    bool crush = lvl > 0.65f;
    ep_gfx_fill_rect(g, rx, y0 + 73, rw, 29, crush ? 0xFF2940u : 0x121218u);
    ep_gfx_stroke_rect(g, rx, y0 + 73, rw, 29, crush ? 0xFF2940u : 0x55555Eu);
    ep_gfx_text_center(g, rx + rw / 2, y0 + 81, crush ? "CRUSH!" : "CLEAN", crush ? 0x09090Cu : 0xB8B8C8u, 2);
}

/* =========================================================================
 * APP 2: OCTAVE FUZZ - Indigo/Magenta/Cyan Dual Harmonic Mirror
 * ========================================================================= */
static void render_octave_fuzz(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float oct_mix = f->state[EP_ST_POT1];
    float lvl = f->smooth_level;
    const int y0 = vp.y;
    const int ph = vp.h - 8; /* 98 px */

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x100A26u, 0x080514u);

    /* Wide panoramic mirror scope */
    int sx = 6, sy = y0 + 4, sw = 470, sh = ph - 22;
    ep_gfx_round_rect(g, sx, sy, sw, sh, 6, 0x0A0618u, 0x462D78u, 1);
    int midy = sy + sh / 2;
    ep_gfx_hline(g, sx + 2, midy, sw - 4, 0x322254u);
    for (int i = 1; i < 10; i++) ep_gfx_vline(g, sx + (sw * i) / 10, sy + 2, sh - 4, 0x170F30u);

    float rect_buf[EP_SIM_SCOPE_LEN];
    for (int i = 0; i < EP_SIM_SCOPE_LEN; i++) {
        rect_buf[i] = fabsf(f->scope_in[i]) * (0.4f + oct_mix * 0.9f) * 1.4f - 0.15f;
    }
    ep_gfx_set_clip(g, sx + 2, sy + 2, sw - 4, sh - 4);
    draw_scope_trace(g, f->scope_in, EP_SIM_SCOPE_LEN, sx + 2, sy + 2, sw - 4, sh - 4, 1.35f, 0x3CEBFFu, 1.6f, 225);
    draw_scope_trace(g, rect_buf, EP_SIM_SCOPE_LEN, sx + 2, sy + 2, sw - 4, sh - 4, 1.25f, 0xEA58FFu, 4.0f, 60);
    draw_scope_trace(g, rect_buf, EP_SIM_SCOPE_LEN, sx + 2, sy + 2, sw - 4, sh - 4, 1.25f, 0xEA58FFu, 2.0f, 245);
    ep_gfx_reset_clip(g);
    ep_gfx_fill_rect_a(g, sx + 4, sy + 4, 148, 18, 0x0A0618u, 200);
    ep_gfx_text(g, sx + 7, sy + 6, "OCTAVE FUZZ", 0xE2D4FFu, 2);

    /* Harmonic blend bar under the scope (scale 2 labels) */
    int hx = 6, hy = sy + sh + 4, hw = 470;
    ep_gfx_round_rect(g, hx, hy, hw, 18, 4, 0x120B2Au, 0x462D78u, 1);
    int split = (int)((float)(hw - 4) * (1.0f - oct_mix));
    if (split > 0) ep_gfx_fill_rect(g, hx + 2, hy + 2, split, 14, 0x269AB5u);
    if (hw - 4 - split > 0) ep_gfx_fill_rect(g, hx + 2 + split, hy + 2, hw - 4 - split, 14, 0xB538D4u);
    ep_gfx_text(g, hx + 8, hy + 2, "DRY F0", 0xFFFFFFu, 2);
    ep_gfx_text_right(g, hx + hw - 8, hy + 2, "+1 OCT", 0xFFFFFFu, 2);

    /* Right: side-by-side F0 / 2F energy meters */
    int mx = 482, my = y0 + 4, mw = 152, mh = ph;
    ep_gfx_round_rect(g, mx, my, mw, mh, 6, 0x0D0820u, 0x462D78u, 1);
    ep_gfx_text_center(g, mx + mw / 2, my + 4, "OCTAVE", 0xE2D4FFu, 2);
    float fund_e = clampf(lvl * (1.0f - oct_mix * 0.35f), 0.0f, 1.0f);
    float oct_e  = clampf(lvl * (0.25f + oct_mix * 0.85f), 0.0f, 1.0f);
    int bar_h = mh - 42;
    int top = my + 22;
    const float ev[2] = { fund_e, oct_e };
    const uint32_t ec[2] = { 0x3CEBFFu, 0xEA58FFu };
    const char *et[2] = { "F0", "2F" };
    for (int k = 0; k < 2; k++) {
        int x = mx + 28 + k * 60;
        ep_gfx_fill_rect(g, x, top, 36, bar_h, 0x1A1334u);
        int h = (int)(ev[k] * (float)bar_h);
        if (h > 0) ep_gfx_fill_rect(g, x, top + bar_h - h, 36, h, ec[k]);
        for (int t = 1; t < 4; t++) ep_gfx_hline(g, x, top + (bar_h * t) / 4, 36, 0x0D0820u);
        ep_gfx_text_center(g, x + 18, top + bar_h + 3, et[k], ec[k], 2);
    }
}

/* =========================================================================
 * APP 3: ECHO - Analog Tape Delay RE-201 studio strip
 * ========================================================================= */
static void draw_tape_reel(ep_gfx_t *g, float cx, float cy, float r, float angle_rad)
{
    ep_gfx_fill_circle(g, cx, cy, r, 0x1F363Au, 255);
    ep_gfx_stroke_circle(g, cx, cy, r, 2.0f, 0x5EE0C4u, 220);
    ep_gfx_fill_circle(g, cx, cy, r * 0.78f, 0x3D2A1Cu, 255);
    ep_gfx_fill_circle(g, cx, cy, r * 0.36f, 0x16292Cu, 255);
    ep_gfx_stroke_circle(g, cx, cy, r * 0.36f, 1.5f, 0xEFC97Au, 240);
    for (int i = 0; i < 3; i++) {
        float a = angle_rad + (float)i * (float)(2.0 * EP_PI / 3.0);
        ep_gfx_thick_line(g, cx + cosf(a) * (r * 0.38f), cy + sinf(a) * (r * 0.38f),
                          cx + cosf(a) * (r * 0.88f), cy + sinf(a) * (r * 0.88f),
                          3.0f, 0xC8D8D6u, 235);
    }
    ep_gfx_fill_circle(g, cx, cy, 4.0f, 0xEFC97Au, 255);
}

static void render_echo(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float time_p = f->state[EP_ST_POT0];
    float fb_p   = f->state[EP_ST_POT1];
    float mix_p  = f->state[EP_ST_POT2];
    float lvl    = f->smooth_level;
    const int y0 = vp.y;
    const int ph = vp.h - 8; /* 98 px */

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x0B1E22u, 0x061013u);

    /* Left: tape deck */
    int dx = 6, dy = y0 + 4, dw = 236, dh = ph;
    ep_gfx_round_rect(g, dx, dy, dw, dh, 7, 0x091619u, 0x265258u, 1);
    ep_gfx_text(g, dx + 6, dy + 4, "TAPE ECHO", 0x4EE0C0u, 2);
    ep_gfx_text_right(g, dx + dw - 6, dy + 4, f->pot_val[0], 0xEFC97Au, 2);

    float speed = 1.2f + (1.0f - time_p) * 4.5f;
    float ang = f->time_sec * speed;
    float lx = (float)(dx + 56), rx = (float)(dx + dw - 56), ry = (float)(dy + 56);
    float tape_y = (float)(dy + dh - 8);
    ep_gfx_thick_line(g, lx, ry + 30.0f, lx + 26.0f, tape_y, 2.0f, 0xB88450u, 220);
    ep_gfx_thick_line(g, lx + 26.0f, tape_y, rx - 26.0f, tape_y, 2.0f, 0xB88450u, 220);
    ep_gfx_thick_line(g, rx - 26.0f, tape_y, rx, ry + 30.0f, 2.0f, 0xB88450u, 220);
    ep_gfx_round_rect(g, dx + 100, dy + dh - 20, 15, 12, 2, 0x6A7E80u, 0xB4CCCCu, 1);
    ep_gfx_round_rect(g, dx + 121, dy + dh - 20, 15, 12, 2, 0x6A7E80u, 0xEFC97Au, 1);
    draw_tape_reel(g, lx, ry, 31.0f, ang);
    draw_tape_reel(g, rx, ry, 31.0f, ang * 1.07f + 0.8f);

    /* Right: wide decaying echo-tap timeline */
    int tx = 248, ty = y0 + 4, tw = 386, th = ph;
    ep_gfx_round_rect(g, tx, ty, tw, th, 6, 0x071215u, 0x265258u, 1);
    ep_gfx_text(g, tx + 7, ty + 4, "ECHO TAPS", 0x9CD4D8u, 2);
    char fb[80];
    snprintf(fb, sizeof(fb), "FB %s  MIX %s", f->pot_val[1], f->pot_val[2]);
    ep_gfx_text_right(g, tx + tw - 7, ty + 4, fb, 0xEFC97Au, 2);

    /* Faint live wet waveform behind taps */
    ep_gfx_set_clip(g, tx + 2, ty + 22, tw - 4, th - 32);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, tx + 6, ty + 22, tw - 12, th - 32, 1.0f, 0x2C6E6Au, 1.2f, 170);
    ep_gfx_reset_clip(g);

    int base = ty + th - 10;
    ep_gfx_hline(g, tx + 8, base, tw - 16, 0x1F3E44u);
    float spacing = 30.0f + time_p * 34.0f;
    float amp = clampf(0.35f + lvl * 0.65f, 0.2f, 1.0f);
    for (int tap = 0; tap < 14; tap++) {
        float px = (float)(tx + 20) + (float)tap * spacing;
        if (px > (float)(tx + tw - 14)) break;
        float tap_a = (tap == 0) ? amp : amp * mix_p * powf(clampf(fb_p * 0.92f, 0.1f, 0.92f), (float)(tap - 1));
        int h = (int)(tap_a * 60.0f);
        if (h < 2) h = 2;
        uint32_t col = (tap == 0) ? 0xEFC97Au : 0x4EE0C0u;
        ep_gfx_fill_rect(g, (int)px - 4, base - h, 9, h, col);
        ep_gfx_fill_circle(g, px, (float)(base - h), 3.5f, 0xFFFFFFu, (uint8_t)(tap_a * 220.0f));
        ep_gfx_vline(g, (int)px, base + 1, 4, 0x2C5A60u);
    }
}

/* =========================================================================
 * APP 4: FLANGER - Aviation-green / cyan Jet-Sweep Comb Radar
 * ========================================================================= */
static void render_flanger(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float rate  = f->state[EP_ST_POT0];
    float depth = f->state[EP_ST_POT1];
    float fb    = f->state[EP_ST_POT2];
    const int y0 = vp.y;

    ep_gfx_fill_rect(g, vp.x, y0, vp.w, vp.h, 0x05110Bu);

    int ax = 6, ay = y0 + 4, aw = 628, ah = vp.h - 26; /* 80 px */
    ep_gfx_round_rect(g, ax, ay, aw, ah, 5, 0x040D08u, 0x1E5E38u, 1);
    for (int i = 1; i < 4; i++) ep_gfx_hline(g, ax + 2, ay + (ah * i) / 4, aw - 4, 0x0E2B1Au);
    for (int i = 1; i < 16; i++) ep_gfx_vline(g, ax + (aw * i) / 16, ay + 2, ah - 4, 0x0E2B1Au);

    int bw = (aw - 8) / EP_LCD_SPEC_BANDS;
    for (int i = 0; i < EP_LCD_SPEC_BANDS; i++) {
        float n = clampf((f->spec_db[i] + 82.0f) / 76.0f, 0.0f, 1.0f);
        int h = (int)(n * (float)(ah - 10));
        if (h > 0) ep_gfx_fill_rect_a(g, ax + 4 + i * bw, ay + ah - 4 - h, bw - 1, h, 0x228858u, 125);
    }

    float lfo_hz = 0.08f + rate * 3.8f;
    float lfo = 0.5f + 0.5f * sinf(f->time_sec * 2.0f * (float)EP_PI * lfo_hz);
    float delay_ms = 0.6f + lfo * (1.5f + depth * 6.5f);

    ep_gfx_set_clip(g, ax + 2, ay + 2, aw - 4, ah - 4);
    float px = 0.0f, py = 0.0f;
    for (int i = 0; i <= 310; i++) {
        float u = (float)i / 310.0f;
        float freq = 50.0f * powf(200.0f, u);
        float phase = 2.0f * (float)EP_PI * freq * (delay_ms * 0.001f);
        float mag = 0.5f + 0.5f * cosf(phase);
        float res = powf(clampf(mag, 0.02f, 1.0f), 1.0f - fb * 0.45f);
        float nx = (float)(ax + 4) + u * (float)(aw - 8);
        float ny = (float)(ay + ah - 6) - res * (float)(ah - 24);
        if (i > 0) {
            ep_gfx_thick_line(g, px, py, nx, ny, 4.0f, 0x38D8E8u, 50);
            ep_gfx_thick_line(g, px, py, nx, ny, 1.8f, 0x62FFA0u, 245);
        }
        px = nx;
        py = ny;
    }
    ep_gfx_reset_clip(g);
    ep_gfx_fill_rect_a(g, ax + 4, ay + 3, 146, 18, 0x040D08u, 210);
    ep_gfx_text(g, ax + 7, ay + 5, "JET FLANGER", 0x52F08Cu, 2);

    /* LFO sweep indicator in the bottom strip (scale 2 = 14 px) */
    int fy = ay + ah + 4;
    ep_gfx_text(g, 8, fy, "LFO", 0x38D8E8u, 2);
    ep_gfx_round_rect(g, 52, fy + 1, 290, 12, 4, 0x0A1F14u, 0x1E5E38u, 1);
    int dot_x = 58 + (int)(lfo * 278.0f);
    ep_gfx_fill_circle(g, (float)dot_x, (float)(fy + 7), 4.5f, 0x62FFA0u, 255);
    char dbuf[48];
    snprintf(dbuf, sizeof(dbuf), "%s  DLY %.1fms", f->pot_val[0], delay_ms);
    ep_gfx_text_right(g, 632, fy, dbuf, 0x62FFA0u, 2);
}

/* =========================================================================
 * APP 5: OPTICAL VIBE - 60s Violet/Gold Optical Photocell
 * ========================================================================= */
static void render_optical_vibe(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float speed = f->state[EP_ST_POT0];
    float inten = f->state[EP_ST_POT1];
    float mix   = f->state[EP_ST_POT2];
    float lvl   = f->smooth_level;
    const int y0 = vp.y;
    const int ph = vp.h - 8; /* 98 px */

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x1B0E30u, 0x0C0618u);

    /* Left: optical chamber */
    float cx = 86.0f;
    float cy = (float)(y0 + vp.h / 2);
    float lfo_hz = 0.4f + speed * 6.5f;
    float phase = f->time_sec * 2.0f * (float)EP_PI * lfo_hz;
    float pulse = 0.5f + 0.5f * sinf(phase);
    float bulb_br = clampf(0.28f + pulse * (0.35f + inten * 0.45f) + lvl * 0.25f, 0.15f, 1.0f);

    ep_gfx_stroke_circle(g, cx, cy, 46.0f, 1.5f, 0x4E327Au, 200);
    ep_gfx_stroke_circle(g, cx, cy, 26.0f, 1.0f, 0x352256u, 180);
    ep_gfx_radial_glow(g, cx, cy, 42.0f * (0.7f + bulb_br * 0.35f), 0xFFB838u, (uint8_t)(bulb_br * 165.0f));

    static const char *CELL_TAG[4] = { "C1", "C2", "C3", "C4" };
    for (int i = 0; i < 4; i++) {
        float a = phase * 0.35f + (float)i * (float)(EP_PI * 0.5) + 0.4f;
        float px = cx + cosf(a) * 36.0f;
        float py = cy + sinf(a) * 36.0f;
        ep_gfx_line(g, cx, cy, px, py, 0xF2C14Eu, (uint8_t)(40.0f + bulb_br * 95.0f));
        ep_gfx_fill_circle(g, px, py, 9.5f, 0x221338u, 255);
        ep_gfx_stroke_circle(g, px, py, 9.5f, 1.6f, 0xB67DFFu, 230);
        ep_gfx_fill_circle(g, px, py, 5.0f, ep_rgb_mix(0x523078u, 0xFFE07Au, bulb_br), 240);
        ep_gfx_text_center(g, (int)px, (int)py - 3, CELL_TAG[i], 0x160B24u, 1);
    }
    ep_gfx_fill_circle(g, cx, cy, 11.0f, ep_rgb_mix(0x8A5618u, 0xFFF3B8u, bulb_br), 255);
    ep_gfx_stroke_circle(g, cx, cy, 11.0f, 1.5f, 0xF2C14Eu, 240);

    /* Middle: wide optical phase waveform */
    int wx = 162, wy = y0 + 4, ww = 306, wh = ph;
    ep_gfx_round_rect(g, wx, wy, ww, wh, 6, 0x120822u, 0x4E327Au, 1);
    ep_gfx_text(g, wx + 7, wy + 4, "OPTICAL VIBE", 0xF2C14Eu, 2);
    ep_gfx_text_right(g, wx + ww - 7, wy + 4, f->pot_val[0], 0xD4A8FFu, 2);
    for (int i = 1; i < 4; i++) ep_gfx_hline(g, wx + 2, wy + 22 + ((wh - 24) * i) / 4, ww - 4, 0x22143Au);
    ep_gfx_set_clip(g, wx + 2, wy + 22, ww - 4, wh - 24);
    draw_scope_trace(g, f->scope_in, EP_SIM_SCOPE_LEN, wx + 4, wy + 22, ww - 8, wh - 24, 1.1f, 0x7A4FB8u, 1.3f, 190);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, wx + 4, wy + 22, ww - 8, wh - 24, 1.3f, 0xF2C14Eu, 3.0f, 60);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, wx + 4, wy + 22, ww - 8, wh - 24, 1.3f, 0xFFD98Au, 1.5f, 250);
    ep_gfx_reset_clip(g);

    /* Right: 4-stage allpass meters + CHORUS / VIBRATO badge */
    int rx = 474, ry = y0 + 4, rw = 160, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x120822u, 0x4E327Au, 1);
    bool vibrato = (mix > 0.50f);   /* matches fx_optical_vibe.c: Cho/Vib knob > 50 % = Vibrato */
    uint32_t bbg = vibrato ? 0x3C185Cu : 0x2A2348u;
    uint32_t bfg = vibrato ? 0xFF8CEBu : 0xF2C14Eu;
    ep_gfx_round_rect(g, rx + 8, ry + 5, rw - 16, 22, 4, bbg, bfg, 1);
    ep_gfx_text_center(g, rx + rw / 2, ry + 9, vibrato ? "VIBRATO" : "CHORUS", bfg, 2);
    for (int s = 0; s < 4; s++) {
        float st_v = 0.5f + 0.5f * sinf(phase + (float)s * 0.7f);
        int by = ry + 33 + s * 15;
        char tag[4];
        snprintf(tag, sizeof(tag), "P%d", s + 1);
        ep_gfx_text(g, rx + 8, by + 1, tag, 0xC4A8E8u, 1);
        ep_gfx_fill_rect(g, rx + 28, by, rw - 36, 11, 0x22143Au);
        int fw = (int)((float)(rw - 36) * clampf(0.15f + st_v * inten * 0.85f, 0.0f, 1.0f));
        ep_gfx_fill_rect(g, rx + 28, by, fw, 11, (s % 2 == 0) ? 0xF2C14Eu : 0xB67DFFu);
    }
}


/* =========================================================================
 * APP 6: VOX MORPH - Vocal Pitch/Formant Transformer
 *        Left: Pitch/Formant X-Y neon orb | Mid: Dual-grain formant spectrum
 *        Right: Harmonic shimmer pillars
 * ========================================================================= */
static void render_vox_morph(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float pitch = f->state[EP_ST_POT0];
    float form  = f->state[EP_ST_POT1];
    float harm  = f->state[EP_ST_POT2];
    float lvl   = f->smooth_level;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x200828u, 0x0A0614u);

    /* Left: Pitch vs Formant 2D XY vector pad */
    int px = 6, py = y0 + 4, pw = 148, phh = ph;
    ep_gfx_round_rect(g, px, py, pw, phh, 6, 0x12061Cu, 0xA8329Au, 1);
    ep_gfx_hline(g, px + 6, py + phh / 2, pw - 12, 0x3A1A4Au);
    ep_gfx_vline(g, px + pw / 2, py + 18, phh - 24, 0x3A1A4Au);
    ep_gfx_text(g, px + 6, py + 4, "PITCH/FMT", 0xFF6CE6u, 1);
    float ox = (float)(px + 14) + pitch * (float)(pw - 28);
    float oy = (float)(py + phh - 12) - form * (float)(phh - 32);
    ep_gfx_radial_glow(g, ox, oy, 22.0f + lvl * 14.0f, 0xFF38D4u, 170);
    ep_gfx_stroke_circle(g, ox, oy, 10.0f + lvl * 5.0f, 1.8f, 0x42F5E8u, 230);
    ep_gfx_fill_circle(g, ox, oy, 5.0f, 0xFFFFFFu, 255);

    /* Middle: Vocal Formant Spectrum + neon wave */
    int mx = 160, my = y0 + 4, mw = 316, mh = ph;
    ep_gfx_round_rect(g, mx, my, mw, mh, 6, 0x0E0718u, 0x42D8D8u, 1);
    ep_gfx_text(g, mx + 7, my + 4, "VOX MORPH", 0xFF5AE0u, 2);
    ep_gfx_text_right(g, mx + mw - 7, my + 4, f->pot_val[0], 0x42F5E8u, 2);
    int bars = 24;
    int bw = (mw - 16) / bars;
    for (int i = 0; i < bars; i++) {
        float db = f->spec_db[(i * EP_LCD_SPEC_BANDS) / bars];
        float norm = clampf((db + 64.0f) / 60.0f, 0.04f, 1.0f);
        int bh = (int)(norm * (float)(mh - 30));
        uint32_t col = ep_rgb_mix(0x42F5E8u, 0xFF38D4u, (float)i / (float)(bars - 1));
        ep_gfx_fill_rect(g, mx + 8 + i * bw, my + mh - 6 - bh, bw - 2, bh, col);
    }
    ep_gfx_set_clip(g, mx + 4, my + 22, mw - 8, mh - 26);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, mx + 4, my + 22, mw - 8, mh - 26, 1.35f, 0xFFFFFFu, 1.4f, 220);
    ep_gfx_reset_clip(g);

    /* Right: Formant shift + Harmonics readout */
    int rx = 482, ry = y0 + 4, rw = 152, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x12061Cu, 0xA8329Au, 1);
    draw_tile(g, rx + 6, ry + 6, rw - 12, 36, "FORMANT", f->pot_val[1], 2, 0x1C0A2Au, 0xFF5AE0u, 0xB890D8u, 0x42F5E8u);
    ep_gfx_text(g, rx + 8, ry + 48, "HARMONICS", 0xD0A0E8u, 1);
    ep_gfx_fill_rect(g, rx + 8, ry + 60, rw - 16, 14, 0x241034u);
    int hw = (int)((float)(rw - 16) * clampf(harm * (0.6f + 0.4f * lvl), 0.0f, 1.0f));
    ep_gfx_fill_rect(g, rx + 8, ry + 60, hw, 14, 0xFF42D8u);
    ep_gfx_text_center(g, rx + rw / 2, ry + 78, "Q:MODE  W:FRZ", 0x8CE8E0u, 1);
}

/* =========================================================================
 * APP 7: ASYM DRIVE - Yellow Asymmetric 3-Diode Curve
 * ========================================================================= */
static void render_asym_drive(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float drv = f->state[EP_ST_POT0];
    float lvl = f->smooth_level;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x2E2606u, 0x141004u);

    /* Left: Yellow Asymmetric Scope */
    int sx = 6, sy = y0 + 4, sw = 330, sh = ph;
    ep_gfx_round_rect(g, sx, sy, sw, sh, 6, 0x161204u, 0xD4B820u, 2);
    ep_gfx_hline(g, sx + 4, sy + sh / 2, sw - 8, 0x3A3210u);
    ep_gfx_set_clip(g, sx + 3, sy + 3, sw - 6, sh - 6);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 4, sy + 4, sw - 8, sh - 8, 1.4f, 0xFFE135u, 3.2f, 75);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 4, sy + 4, sw - 8, sh - 8, 1.4f, 0xFFF394u, 1.6f, 255);
    ep_gfx_reset_clip(g);
    ep_gfx_fill_rect_a(g, sx + 5, sy + 5, 198, 19, 0x161204u, 215);
    ep_gfx_text(g, sx + 8, sy + 7, "ASYM DRIVE", 0xFFE135u, 2);

    /* Center: Asymmetric 2-vs-1 Diode Transfer Curve */
    int cx = 342, cy = y0 + 4, cw = 136, ch = ph;
    ep_gfx_round_rect(g, cx, cy, cw, ch, 6, 0x1A1506u, 0xB89C1Au, 1);
    ep_gfx_text_center(g, cx + cw / 2, cy + 4, "ASYM 3-DIODE", 0xFFE135u, 1);
    int midy = cy + 54;
    ep_gfx_hline(g, cx + 8, midy, cw - 16, 0x3E3512u);
    ep_gfx_vline(g, cx + cw / 2, cy + 18, ch - 24, 0x3E3512u);
    float gain = 1.8f + drv * 10.0f;
    float lx = (float)(cx + 10), ly = (float)midy + 0.86f * tanhf(gain * 0.5f) * 30.0f;
    for (int i = 1; i <= 48; i++) {
        float u = -1.0f + 2.0f * ((float)i / 48.0f);
        float c = (u >= 0.0f) ? (1.18f * tanhf(u * gain * 0.4f)) : (0.86f * tanhf(u * gain * 0.62f));
        float nx = (float)(cx + 10) + ((float)i / 48.0f) * (float)(cw - 20);
        float ny = (float)midy - c * 28.0f;
        ep_gfx_thick_line(g, lx, ly, nx, ny, 2.0f, 0xFFE135u, 250);
        lx = nx; ly = ny;
    }

    /* Right: Asym Drive badge + live meter */
    int rx = 484, ry = y0 + 4, rw = 150, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x262008u, 0xFFE135u, 1);
    ep_gfx_text_center(g, rx + rw / 2, ry + 8, "ASYM OD", 0xFFE135u, 2);
    ep_gfx_text_center(g, rx + rw / 2, ry + 28, "EVEN HARMONICS", 0xD4C06Au, 1);
    ep_gfx_fill_rect(g, rx + 10, ry + 48, rw - 20, 16, 0x161204u);
    ep_gfx_fill_rect(g, rx + 10, ry + 48, (int)((float)(rw - 20) * lvl), 16, 0xFFE135u);
    ep_gfx_text_center(g, rx + rw / 2, ry + 74, "Q:ASYM  W:TIGHT", 0xF0DF80u, 1);
}

/* =========================================================================
 * APP 8: MID DRIVE - Green 720 Hz Mid-Hump Mountain
 * ========================================================================= */
static void render_mid_drive(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float tone = f->state[EP_ST_POT1];
    float lvl  = f->smooth_level;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x072614u, 0x04120Au);

    /* Left: Emerald Oscilloscope */
    int sx = 6, sy = y0 + 4, sw = 310, sh = ph;
    ep_gfx_round_rect(g, sx, sy, sw, sh, 6, 0x05140Bu, 0x3AE868u, 2);
    ep_gfx_hline(g, sx + 4, sy + sh / 2, sw - 8, 0x143822u);
    ep_gfx_set_clip(g, sx + 3, sy + 3, sw - 6, sh - 6);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 4, sy + 4, sw - 8, sh - 8, 1.4f, 0x3AE868u, 3.2f, 75);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 4, sy + 4, sw - 8, sh - 8, 1.4f, 0xA8FFBEu, 1.5f, 255);
    ep_gfx_reset_clip(g);
    ep_gfx_fill_rect_a(g, sx + 5, sy + 5, 198, 19, 0x05140Bu, 215);
    ep_gfx_text(g, sx + 8, sy + 7, "MID DRIVE", 0x3AE868u, 2);

    /* Center: Iconic 720 Hz Mid-Hump EQ Curve */
    int ex = 322, ey = y0 + 4, ew = 166, eh = ph;
    ep_gfx_round_rect(g, ex, ey, ew, eh, 6, 0x07180Eu, 0x2AB852u, 1);
    ep_gfx_text_center(g, ex + ew / 2, ey + 4, "720Hz MID HUMP", 0x7CFF9Eu, 1);
    float px = (float)(ex + 8), py = (float)(ey + eh - 14);
    for (int i = 1; i <= 40; i++) {
        float u = (float)i / 40.0f; /* log freq 0..1 */
        float hump = expf(-((u - 0.48f) * (u - 0.48f)) / 0.045f) * (0.75f + 0.25f * lvl);
        float hi_roll = (u > 0.55f) ? ((u - 0.55f) * (1.1f - tone) * 1.4f) : 0.0f;
        float val = clampf(0.22f + hump * 0.72f - hi_roll, 0.05f, 0.96f);
        float nx = (float)(ex + 8) + u * (float)(ew - 16);
        float ny = (float)(ey + eh - 10) - val * (float)(eh - 28);
        ep_gfx_thick_line(g, px, py, nx, ny, 2.2f, 0x3AE868u, 245);
        px = nx; py = ny;
    }

    /* Right: Warm/Bright Card */
    int rx = 494, ry = y0 + 4, rw = 140, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x0A2415u, 0x3AE868u, 1);
    ep_gfx_text_center(g, rx + rw / 2, ry + 8, "WARM/BRIGHT", 0x3AE868u, 2);
    ep_gfx_text_center(g, rx + rw / 2, ry + 30, "SYM DIODE CLIP", 0x90E0A8u, 1);
    draw_tile(g, rx + 8, ry + 44, rw - 16, 34, "TONE", f->pot_val[1], 2, 0x06160Cu, 0x2AB852u, 0x80C898u, 0xA8FFBEu);
    ep_gfx_text_center(g, rx + rw / 2, ry + 82, "Q:WARM/BRT  W:FAT", 0x88E0A0u, 1);
}

/* =========================================================================
 * APP 9: ANALOG CHORUS - Sky Blue BBD Twin-Wave Ocean (Vintage / Warm / Bright)
 * ========================================================================= */
static void render_analog_chorus(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float rate  = 0.2f + 6.3f * f->state[EP_ST_POT0] * f->state[EP_ST_POT0];
    float depth = f->state[EP_ST_POT1];
    float phs   = f->time_sec * rate * 6.28318f;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x082238u, 0x05101Eu);

    /* Left: Twin BBD Modulated Chorus Waves */
    int wx = 6, wy = y0 + 4, ww = 456, wh = ph;
    ep_gfx_round_rect(g, wx, wy, ww, wh, 6, 0x061424u, 0x4CC9FFu, 1);
    ep_gfx_text(g, wx + 8, wy + 5, "ANALOG CHORUS BBD", 0x4CC9FFu, 2);
    ep_gfx_text_right(g, wx + ww - 8, wy + 5, f->pot_val[0], 0xA8E4FFu, 2);
    float px1 = (float)(wx + 8), py1 = (float)(wy + 56), px2 = px1, py2 = py1;
    for (int i = 1; i <= 64; i++) {
        float u = (float)i / 64.0f;
        float nx = (float)(wx + 8) + u * (float)(ww - 16);
        float a1 = sinf(u * 12.56f + phs) * (10.0f + 22.0f * depth);
        float a2 = sinf(u * 12.56f + phs + 1.8f) * (10.0f + 22.0f * depth);
        float ny1 = (float)(wy + 58) + a1;
        float ny2 = (float)(wy + 58) + a2;
        ep_gfx_thick_line(g, px1, py1, nx, ny1, 2.2f, 0x4CC9FFu, 240);
        ep_gfx_thick_line(g, px2, py2, nx, ny2, 1.8f, 0x90F0FFu, 165);
        px1 = nx; py1 = ny1; px2 = nx; py2 = ny2;
    }
    ep_gfx_set_clip(g, wx + 6, wy + 24, ww - 12, wh - 28);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, wx + 6, wy + 24, ww - 12, wh - 28, 1.15f, 0xFFFFFFu, 1.2f, 180);
    ep_gfx_reset_clip(g);

    /* Right: Vintage / Warm / Bright Card */
    int rx = 468, ry = y0 + 4, rw = 166, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x0A1C30u, 0x4CC9FFu, 1);
    draw_tile(g, rx + 8, ry + 6, rw - 16, 36, "DEPTH", f->pot_val[1], 2, 0x061220u, 0x3A9AD0u, 0x80C8F0u, 0x4CC9FFu);
    draw_tile(g, rx + 8, ry + 46, rw - 16, 34, "LEVEL", f->pot_val[2], 2, 0x061220u, 0x3A9AD0u, 0x80C8F0u, 0xA8E4FFu);
    ep_gfx_text_center(g, rx + rw / 2, ry + 84, "Q:VINT/WARM/BRT W:BRT", 0x7AD0FFu, 1);
}

/* =========================================================================
 * APP 10: OPTO TREMOLO - Forest Green Optical Chopper: Morphing LFO Shape
 * ========================================================================= */
static void render_tremolo(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float rate  = 0.5f + 11.5f * f->state[EP_ST_POT0] * f->state[EP_ST_POT0];
    float wave  = f->state[EP_ST_POT1];
    float depth = f->state[EP_ST_POT2];
    float lfo   = fmodf(f->time_sec * rate, 1.0f);
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x082616u, 0x04120Au);

    /* Left: Live Morphing TRI -> SINE -> SQR Envelope Curve */
    int wx = 6, wy = y0 + 4, ww = 390, wh = ph;
    ep_gfx_round_rect(g, wx, wy, ww, wh, 6, 0x06160Du, 0x2CE078u, 1);
    ep_gfx_text(g, wx + 8, wy + 5, "OPTO TREMOLO", 0x2CE078u, 2);
    ep_gfx_text_right(g, wx + ww - 8, wy + 5, f->pot_val[1], 0x90FFB8u, 2);
    float px = (float)(wx + 8), py = (float)(wy + wh - 12);
    for (int i = 0; i <= 64; i++) {
        float u = fmodf((float)i / 32.0f + lfo, 1.0f);
        float tri = 1.0f - 2.0f * fabsf(2.0f * u - 1.0f);
        float shp = 0.5f + 0.5f * tanhf(tri * (1.2f + wave * 14.0f));
        float env = 1.0f - depth * (1.0f - shp);
        float nx = (float)(wx + 8) + ((float)i / 64.0f) * (float)(ww - 16);
        float ny = (float)(wy + wh - 10) - env * (float)(wh - 36);
        if (i > 0) ep_gfx_thick_line(g, px, py, nx, ny, 2.5f, 0x2CE078u, 245);
        px = nx; py = ny;
    }

    /* Right: Pulsing VCA Optical Lamp */
    int rx = 402, ry = y0 + 4, rw = 232, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x071A10u, 0x2CE078u, 1);
    float cur_tri = 1.0f - 2.0f * fabsf(2.0f * lfo - 1.0f);
    float lamp = 1.0f - depth * (0.5f - 0.5f * tanhf(cur_tri * (1.2f + wave * 14.0f)));
    ep_gfx_radial_glow(g, (float)(rx + 56), (float)(ry + rh / 2), 34.0f, 0x2CE078u, (uint8_t)(lamp * 230.0f));
    ep_gfx_fill_circle(g, (float)(rx + 56), (float)(ry + rh / 2), 18.0f, ep_rgb_mix(0x0A2414u, 0xA8FFCCu, lamp), 255);
    draw_tile(g, rx + 106, ry + 8, rw - 114, 36, "RATE", f->pot_val[0], 2, 0x05140Bu, 0x229954u, 0x70C890u, 0x2CE078u);
    draw_tile(g, rx + 106, ry + 48, rw - 114, 34, "DEPTH", f->pot_val[2], 2, 0x05140Bu, 0x229954u, 0x70C890u, 0x90FFB8u);
    ep_gfx_text_center(g, rx + rw / 2, ry + 85, "Q:2X RATE  W:TUBE BIAS", 0x7AE8A0u, 1);
}

/* =========================================================================
 * APP 11: 4D SPATIAL - Lavender: 4 Push-Buttons + 3D Ribbon
 * ========================================================================= */
static void render_spatial_4d(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    int mode = (int)(f->state[EP_ST_POT0] * 3.99f) & 3;
    float width = f->state[EP_ST_POT1];
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x221638u, 0x0E091Au);

    /* Left: 4 Spatial Mode Push-Buttons */
    int bx = 6, by = y0 + 4, bw = 264, bh = ph;
    ep_gfx_round_rect(g, bx, by, bw, bh, 6, 0x160E28u, 0xC490FFu, 1);
    ep_gfx_text(g, bx + 10, by + 5, "4D SPATIAL", 0xD8B4FFu, 2);
    for (int i = 0; i < 4; i++) {
        int px = bx + 14 + i * 60;
        int py = by + 28;
        bool sel = (i == mode);
        uint32_t bg = sel ? 0xC490FFu : 0x221836u;
        uint32_t fg = sel ? 0x0E091Au : 0x9A80C0u;
        ep_gfx_round_rect(g, px, py, 50, 48, 5, bg, sel ? 0xFFFFFFu : 0x5A4088u, sel ? 2 : 1);
        char num[4]; snprintf(num, sizeof(num), "%d", i + 1);
        ep_gfx_text_center(g, px + 25, py + 12, num, fg, 3);
    }
    ep_gfx_text_center(g, bx + bw / 2, by + 82, "Q:NEXT MODE  W:STUDIO", 0xB898E8u, 1);

    /* Right: Counter-Phase 3D Spatial Ribbon */
    int sx = 276, sy = y0 + 4, sw = 358, sh = ph;
    ep_gfx_round_rect(g, sx, sy, sw, sh, 6, 0x120B22u, 0x9E6CE8u, 1);
    ep_gfx_text(g, sx + 8, sy + 5, "ZERO-WOBBLE 3D FIELD", 0xC490FFu, 2);
    float t = f->time_sec * (1.2f + (float)mode * 0.6f);
    float lx1 = (float)(sx + 8), ly1 = (float)(sy + 58), lx2 = lx1, ly2 = ly1;
    for (int i = 1; i <= 56; i++) {
        float u = (float)i / 56.0f;
        float nx = (float)(sx + 8) + u * (float)(sw - 16);
        float spread = (8.0f + 22.0f * width) * sinf(u * 9.42f + t);
        float ny1 = (float)(sy + 58) - spread;
        float ny2 = (float)(sy + 58) + spread;
        ep_gfx_thick_line(g, lx1, ly1, nx, ny1, 2.2f, 0xD8A8FFu, 235);
        ep_gfx_thick_line(g, lx2, ly2, nx, ny2, 2.2f, 0x70D8FFu, 210);
        lx1 = nx; ly1 = ny1; lx2 = nx; ly2 = ny2;
    }
}

/* =========================================================================
 * APP 12: POLY OVERTONE - Blue-Silver Harmonic Pillars
 * ========================================================================= */
static void render_poly_overtone(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float bal = f->state[EP_ST_POT2];
    float lvl = f->smooth_level;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x0A223Cu, 0x050E1Au);

    /* Left: Harmonic Overtone Organ Pillars (SUB / FUND / 2ND / 3RD / OCT) */
    int hx = 6, hy = y0 + 4, hw = 250, hh = ph;
    ep_gfx_round_rect(g, hx, hy, hw, hh, 6, 0x071526u, 0x58B4FFu, 1);
    ep_gfx_text(g, hx + 8, hy + 5, "POLY OVERTONES", 0x58B4FFu, 2);
    static const char *const tags[5] = { "SUB", "1X", "2X", "3X", "OCT" };
    for (int i = 0; i < 5; i++) {
        int px = hx + 12 + i * 46;
        float amp = clampf((0.25f + 0.75f * lvl) * (i == 1 ? 1.0f : (0.35f + 0.65f * bal)), 0.08f, 1.0f);
        int bh = (int)(amp * 52.0f);
        ep_gfx_fill_rect(g, px, hy + 76 - bh, 34, bh, ep_rgb_mix(0x2A78D8u, 0xB8ECFFu, (float)i / 4.0f));
        ep_gfx_text_center(g, px + 17, hy + 80, tags[i], 0x9AD4FFu, 1);
    }

    /* Right: Shimmer Oscilloscope + Readouts */
    int sx = 262, sy = y0 + 4, sw = 372, sh = ph;
    ep_gfx_round_rect(g, sx, sy, sw, sh, 6, 0x061220u, 0x4A98E0u, 1);
    ep_gfx_set_clip(g, sx + 4, sy + 4, sw - 8, sh - 24);
    draw_scope_trace(g, f->scope_in,  EP_SIM_SCOPE_LEN, sx + 4, sy + 4, sw - 8, sh - 24, 1.1f, 0x3A6898u, 1.2f, 180);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, sx + 4, sy + 4, sw - 8, sh - 24, 1.3f, 0x80D8FFu, 2.2f, 245);
    ep_gfx_reset_clip(g);
    ep_gfx_text(g, sx + 10, sy + sh - 16, "Q:UNI/OCT/SUB  W:HOLD", 0x9AD4FFu, 1);
    ep_gfx_text_right(g, sx + sw - 10, sy + sh - 18, f->pot_val[1], 0xB8ECFFu, 2);
}

/* =========================================================================
 * APP 13: AUTO WAH - Gold Resonant Filter Sweep + Envelope
 * ========================================================================= */
static void render_dynamic_wah(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float sens = f->state[EP_ST_POT0];
    float man  = f->state[EP_ST_POT1];
    float lvl  = f->smooth_level;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x28200Au, 0x120E05u);

    /* Left: Animated Resonant Bandpass Peak Graph */
    int fx = 6, fy = y0 + 4, fw = 434, fh = ph;
    ep_gfx_round_rect(g, fx, fy, fw, fh, 6, 0x161206u, 0xF5C451u, 1);
    ep_gfx_text(g, fx + 8, fy + 5, "AUTO WAH", 0xF5C451u, 2);
    float peak_u = clampf(0.15f + man * 0.35f + lvl * sens * 0.55f, 0.10f, 0.90f);
    float px = (float)(fx + 8), py = (float)(fy + fh - 10);
    for (int i = 1; i <= 64; i++) {
        float u = (float)i / 64.0f;
        float d = (u - peak_u) * 6.5f;
        float mag = 1.0f / (1.0f + d * d);
        float nx = (float)(fx + 8) + u * (float)(fw - 16);
        float ny = (float)(fy + fh - 10) - mag * (float)(fh - 34);
        ep_gfx_thick_line(g, px, py, nx, ny, 2.4f, 0xF5C451u, 250);
        px = nx; py = ny;
    }
    int pkx = fx + 8 + (int)(peak_u * (float)(fw - 16));
    ep_gfx_vline(g, pkx, fy + 24, fh - 30, 0xFFE8A0u);

    /* Right: Envelope Meter + Mode Hint */
    int rx = 446, ry = y0 + 4, rw = 188, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x1B1608u, 0xC89C38u, 1);
    draw_tile(g, rx + 8, ry + 6, rw - 16, 36, "MANUAL", f->pot_val[1], 2, 0x120E04u, 0xB89030u, 0xC8B070u, 0xF5C451u);
    ep_gfx_text(g, rx + 10, ry + 48, "ENVELOPE", 0xD8C080u, 1);
    ep_gfx_fill_rect(g, rx + 10, ry + 60, rw - 20, 14, 0x100C04u);
    ep_gfx_fill_rect(g, rx + 10, ry + 60, (int)((float)(rw - 20) * lvl), 14, 0xF5C451u);
    ep_gfx_text_center(g, rx + rw / 2, ry + 80, "Q:UP/DN/HUMAN W:TMP", 0xE8D08Au, 1);
}

/* =========================================================================
 * APP 14: PHASE SHIFTER - Lime Green All-Pass Notch Comb Sweep
 * ========================================================================= */
static void render_phase_shifter(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float rate  = 0.1f + 7.9f * f->state[EP_ST_POT0] * f->state[EP_ST_POT0];
    float depth = f->state[EP_ST_POT1];
    float res   = f->state[EP_ST_POT2];
    float sweep = 0.5f + 0.5f * sinf(f->time_sec * rate * 6.28318f);
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x102806u, 0x071204u);

    /* Left: Sweeping Multi-Notch Comb Curve */
    int cx = 6, cy = y0 + 4, cw = 456, ch = ph;
    ep_gfx_round_rect(g, cx, cy, cw, ch, 6, 0x0A1605u, 0x7CFF3Au, 1);
    ep_gfx_text(g, cx + 8, cy + 5, "PHASE SHIFTER", 0x7CFF3Au, 2);
    ep_gfx_text_right(g, cx + cw - 8, cy + 5, f->pot_val[0], 0xC8FF9Eu, 2);
    float px = (float)(cx + 8), py = (float)(cy + 44);
    for (int i = 1; i <= 72; i++) {
        float u = (float)i / 72.0f;
        float notch = 0.5f + 0.5f * cosf((u * 4.0f - sweep * depth) * 6.28318f);
        float curve = powf(notch, 0.6f + res * 2.4f);
        float nx = (float)(cx + 8) + u * (float)(cw - 16);
        float ny = (float)(cy + ch - 12) - curve * (float)(ch - 38);
        ep_gfx_thick_line(g, px, py, nx, ny, 2.2f, 0x7CFF3Au, 245);
        px = nx; py = ny;
    }

    /* Right: Stage & Resonance Panel */
    int rx = 468, ry = y0 + 4, rw = 166, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x0D1E07u, 0x62CC2Eu, 1);
    draw_tile(g, rx + 8, ry + 6, rw - 16, 36, "DEPTH", f->pot_val[1], 2, 0x081404u, 0x4EA822u, 0x9AD87Au, 0x7CFF3Au);
    draw_tile(g, rx + 8, ry + 46, rw - 16, 34, "RESONANCE", f->pot_val[2], 2, 0x081404u, 0x4EA822u, 0x9AD87Au, 0xC8FF9Eu);
    ep_gfx_text_center(g, rx + rw / 2, ry + 84, "Q:STG/RISE/STEP W:HLD", 0xA8F080u, 1);
}

/* =========================================================================
 * APP 15: PITCH VIBRATO - Teal-Blue Pitch Modulation + Rise Time Swell
 * ========================================================================= */
static void render_vibrato(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float rate  = 0.5f + 9.5f * f->state[EP_ST_POT0] * f->state[EP_ST_POT0];
    float depth = f->state[EP_ST_POT1];
    float rise  = f->state[EP_ST_POT2];
    float phs   = f->time_sec * rate * 6.28318f;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x062430u, 0x041018u);

    /* Left: Swelling Pitch-Bend Sine Wave */
    int wx = 6, wy = y0 + 4, ww = 414, wh = ph;
    ep_gfx_round_rect(g, wx, wy, ww, wh, 6, 0x05141Cu, 0x38E0FFu, 1);
    ep_gfx_text(g, wx + 8, wy + 5, "PITCH VIBRATO", 0x38E0FFu, 2);
    ep_gfx_text_right(g, wx + ww - 8, wy + 5, f->pot_val[0], 0x98F0FFu, 2);
    float px = (float)(wx + 8), py = (float)(wy + 58);
    for (int i = 1; i <= 64; i++) {
        float u = (float)i / 64.0f;
        float env = clampf(u / (0.08f + rise * 0.85f), 0.0f, 1.0f);
        float nx = (float)(wx + 8) + u * (float)(ww - 16);
        float ny = (float)(wy + 58) - sinf(u * 18.84f + phs) * env * (6.0f + 26.0f * depth);
        ep_gfx_thick_line(g, px, py, nx, ny, 2.3f, 0x38E0FFu, 245);
        px = nx; py = ny;
    }

    /* Right: Pitch Swing Needle + Rise Tile */
    int rx = 426, ry = y0 + 4, rw = 208, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x071A24u, 0x38E0FFu, 1);
    float swing = sinf(phs) * depth;
    ep_gfx_text_center(g, rx + rw / 2, ry + 6, "PITCH BEND", 0x98F0FFu, 1);
    ep_gfx_hline(g, rx + 16, ry + 26, rw - 32, 0x1E4658u);
    int nx = rx + rw / 2 + (int)(swing * 76.0f);
    ep_gfx_fill_circle(g, (float)nx, (float)(ry + 26), 6.0f, 0x38E0FFu, 255);
    draw_tile(g, rx + 10, ry + 42, rw - 20, 36, "RISE TIME", f->pot_val[2], 2, 0x05121Au, 0x2698B4u, 0x78C8E0u, 0x38E0FFu);
    ep_gfx_text_center(g, rx + rw / 2, ry + 83, "Q:SWELL  W:CUSTOM", 0x80DCF0u, 1);
}

/* =========================================================================
 * APP 16: ROTARY CAB - Cream/Gold Dual-Rotor Horn + Bass Drum
 * ========================================================================= */
static void render_rotary(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    float spd = 0.55f + 1.15f * f->state[EP_ST_POT0];
    float bal = f->state[EP_ST_POT1];
    float lvl = f->smooth_level;
    int y0 = vp.y, ph = vp.h - 8;

    ep_gfx_grad_v(g, vp.x, y0, vp.w, vp.h, 0x282214u, 0x120F09u);

    /* Left: Spinning Treble Horn Rotor */
    int hx = 6, hy = y0 + 4, hw = 148, hh = ph;
    ep_gfx_round_rect(g, hx, hy, hw, hh, 6, 0x18140Cu, 0xF2D49Bu, 1);
    ep_gfx_text_center(g, hx + hw / 2, hy + 4, "TREBLE HORN", 0xF2D49Bu, 1);
    float hcx = (float)(hx + hw / 2), hcy = (float)(hy + 55);
    float hang = f->time_sec * 3.8f * spd;
    ep_gfx_stroke_circle(g, hcx, hcy, 30.0f, 1.8f, 0x8A7854u, 220);
    ep_gfx_thick_line(g, hcx - cosf(hang) * 26.0f, hcy - sinf(hang) * 26.0f,
                         hcx + cosf(hang) * 26.0f, hcy + sinf(hang) * 26.0f, 5.0f, 0xFF88D8u, 245);
    ep_gfx_fill_circle(g, hcx, hcy, 6.0f, 0xF2D49Bu, 255);

    /* Center: Spinning Bass Drum Rotor */
    int dx = 160, dy = y0 + 4, dw = 148, dh = ph;
    ep_gfx_round_rect(g, dx, dy, dw, dh, 6, 0x18140Cu, 0xF2D49Bu, 1);
    ep_gfx_text_center(g, dx + dw / 2, dy + 4, "BASS DRUM", 0xF2D49Bu, 1);
    float dcx = (float)(dx + dw / 2), dcy = (float)(dy + 55);
    float dang = f->time_sec * 2.4f * spd;
    ep_gfx_stroke_circle(g, dcx, dcy, 30.0f, 1.8f, 0x8A7854u, 220);
    ep_gfx_radial_glow(g, dcx + cosf(dang) * 16.0f, dcy + sinf(dang) * 16.0f, 16.0f, 0x62C4FFu, 200);
    ep_gfx_fill_circle(g, dcx + cosf(dang) * 18.0f, dcy + sinf(dang) * 18.0f, 8.0f, 0x8CE0FFu, 255);
    ep_gfx_fill_circle(g, dcx, dcy, 5.0f, 0xF2D49Bu, 255);

    /* Right: Doppler Scope + Horn/Drum Balance */
    int rx = 314, ry = y0 + 4, rw = 320, rh = ph;
    ep_gfx_round_rect(g, rx, ry, rw, rh, 6, 0x14110Au, 0xC8AE7Cu, 1);
    ep_gfx_text(g, rx + 8, ry + 5, "ROTARY CAB", 0xF2D49Bu, 2);
    ep_gfx_text_right(g, rx + rw - 8, ry + 5, f->pot_val[0], 0xFF9EE0u, 2);
    ep_gfx_set_clip(g, rx + 6, ry + 24, rw - 12, rh - 44);
    draw_scope_trace(g, f->scope_out, EP_SIM_SCOPE_LEN, rx + 6, ry + 24, rw - 12, rh - 44, 1.25f + lvl * 0.2f, 0xF2D49Bu, 1.8f, 240);
    ep_gfx_reset_clip(g);
    ep_gfx_text(g, rx + 8, ry + rh - 16, "Q:FAST/SLOW  W:BRAKE", 0xD8C49Au, 1);
    ep_gfx_fill_rect(g, rx + rw - 110, ry + rh - 14, 100, 8, 0x2A2418u);
    ep_gfx_fill_rect(g, rx + rw - 110, ry + rh - 14, (int)(100.0f * bal), 8, 0xFF88D8u);
}

/* =========================================================================
 * Main 640x172 LCD Render Entrypoint
 * ========================================================================= */
void ep_lcd_render(ep_gfx_t *lcd, const ep_lcd_frame_t *f)
{
    int focus_fx = (int)roundf(f->state[EP_ST_EFFECT]);
    if (focus_fx < 0 || focus_fx >= EP_SIM_NUM_EFFECTS) focus_fx = 0;
    int render_fx = f->picker_open ? -2 : (f->chain_editor ? -1 : focus_fx);

    ep_ui_layout_t layout = { true, true };
    ep_rect_t vp = ep_ui_viewport(&layout);

    /* 1. Render active effect app (or the Chain Rack editor) inside the 640x106 viewport */
    ep_gfx_set_clip(lcd, vp.x, vp.y, vp.w, vp.h);
    switch (render_fx) {
        case -2: draw_effect_picker(lcd, f, vp); break;
        case -1: draw_chain_editor(lcd, f, vp);  break;
        case 0: render_overdrive(lcd, f, vp);   break;
        case 1: render_fuzz(lcd, f, vp);        break;
        case 2: render_octave_fuzz(lcd, f, vp); break;
        case 3: render_echo(lcd, f, vp);        break;
        case 4: render_flanger(lcd, f, vp);     break;
        case 5: render_optical_vibe(lcd, f, vp);     break;
        case 6: render_vox_morph(lcd, f, vp); break;
        case 7: render_asym_drive(lcd, f, vp);    break;
        case 8: render_mid_drive(lcd, f, vp); break;
        case 9: render_analog_chorus(lcd, f, vp); break;
        case 10: render_tremolo(lcd, f, vp);    break;
        case 11: render_spatial_4d(lcd, f, vp); break;
        case 12: render_poly_overtone(lcd, f, vp); break;
        case 13: render_dynamic_wah(lcd, f, vp); break;
        case 14: render_phase_shifter(lcd, f, vp); break;
        case 15: render_vibrato(lcd, f, vp);    break;
        case 16: render_rotary(lcd, f, vp);     break;
        default: break;
    }

    /* Subtle translucent overlay if True Bypass is active */
    bool bypassed = f->state[EP_ST_BYPASS] > 0.5f;
    if (bypassed) {
        ep_gfx_fill_rect_a(lcd, vp.x, vp.y, vp.w, vp.h, 0x08080Cu, 120);
        int bx = vp.x + vp.w / 2 - 110;
        int by = vp.y + vp.h / 2 - 20;
        ep_gfx_round_rect(lcd, bx, by, 220, 40, 8, 0x261214u, 0xFF5A5Au, 2);
        ep_gfx_text_center(lcd, vp.x + vp.w / 2, by + 13, "TRUE BYPASS", 0xFF8888u, 2);
    }
    ep_gfx_reset_clip(lcd);

    /* 2. Draw OS top status strip (24 px, scale=2 readable pills) */
    draw_chain_status_strip(lcd, f);

    /* 3. Draw OS/SDK bottom potentiometer bar (42 px, scale=2 labels & values) */
    ep_ui_pot_bar_t bar;
    bar.style = EP_POT_BAR_LINEAR;
    bar.accent_rgb = APP_ACCENT[focus_fx];
    for (int i = 0; i < EP_NUM_POTS; i++) {
        bar.slot[i].label = ep_sim_pot_name(focus_fx, i);
        bar.slot[i].value = f->pot_val[i];
        bar.slot[i].norm  = f->state[EP_ST_POT0 + i];
    }
    ep_sdk_draw_pot_bar(lcd, &bar);
}

/* =========================================================================
 * Multi-FX Chain UI (compact retro-modern): live mini chain bar in the 24 px OS
 * status strip + 6-slot Chain Rack editor inside the 640x106 app viewport.
 * All primary text uses scale >= 2 (14 px = 1.84 mm on 3.49" hardware).
 * ========================================================================= */
static const uint32_t CHAIN_ACCENT[EP_SIM_NUM_EFFECTS] = {
    0xFFB454u, 0xFF3347u, 0xD866FFu, 0x4EE0C0u, 0x52F08Cu, 0xF2C14Eu,
    0xFF42D8u, 0xFFE135u, 0x3AE868u, 0x4CC9FFu, 0x2CE078u, 0xC490FFu,
    0x58B4FFu, 0xF5C451u, 0x7CFF3Au, 0x38E0FFu, 0xF2D49Bu,
};

#define EP_CHAIN_PAGE_SLOTS 6

/* top strip (24 px): [<] 6 pills [>] | effect name (tap = picker) | CHAIN | CPU | FX ON */
#define EP_CHAIN_PAGE_SLOTS 6
#define EP_CHAIN_PAGES ((EP_CHAIN_MAX_SLOTS + EP_CHAIN_PAGE_SLOTS - 1) / EP_CHAIN_PAGE_SLOTS)

/* Top strip layout (x, width): [<]2..22 | pills 24.. | [>]196..216 | name 218..304 |
 * [ON/OFF]306..350 | [SOLO]353..403 | [CHAIN]406..470 | CPU 473..523 | [FX ON]526..638 */
#define NAV_W   20
#define NAVL_X  2
#define PILL_X0 24
#define PILL_W  27
#define PILL_P  29     /* 27 px pill + 2 px gap -> last right edge = 196 */
#define NAVR_X  196
#define PILL_Y  2
#define PILL_H  20
#define NAME_X0 218
#define NAME_X1 304
#define SEL_X   306
#define SEL_W   44
#define SOLO_X  353
#define SOLO_W  50
#define CHAIN_BTN_X 406
#define CHAIN_BTN_W 64
#define CPU_X   473
#define CPU_W   50
#define MST_X   526
#define MST_W   112

/* chain editor: [<] 6 cards [>] , footer with page tabs */
#define ED_NAV_W  22
#define ED_LX     2
#define ED_RX     616
#define ED_X0     28
#define ED_CARD_W 88
#define ED_PITCH  98
#define ED_Y      27
#define ED_H      80
#define ED_BTN_Y  (ED_Y + ED_H - 21)
#define ED_BTN_H  18
#define ED_BADGE_Y (ED_Y + 37)
#define ED_BADGE_H 18
#define TAB_X0    150
#define TAB_W     72
#define TAB_P     76
#define TAB_Y_OFF 20   /* footer top = vp.y + vp.h - 20 */

static int chain_page_of(const ep_lcd_frame_t *f)
{
    int pg = f->chain_page;
    if (pg < 0) pg = f->chain.focus_pos / EP_CHAIN_PAGE_SLOTS;
    if (pg >= EP_CHAIN_PAGES) pg = EP_CHAIN_PAGES - 1;
    return pg;
}

static int pill_x(int vis_idx) { return PILL_X0 + vis_idx * PILL_P; }
static int card_x(int vis_idx) { return ED_X0 + vis_idx * ED_PITCH; }
static int tab_x(int pg) { return TAB_X0 + pg * TAB_P; }

static void draw_small_arrow(ep_gfx_t *g, int x, int cy, uint32_t col)
{
    ep_gfx_hline(g, x, cy, 4, col);
    ep_gfx_pixel(g, x + 2, cy - 1, col);
    ep_gfx_pixel(g, x + 2, cy + 1, col);
    ep_gfx_pixel(g, x + 3, cy, col);
}

/* Big clickable page arrow button. dir < 0 draws a "<" chevron pointing LEFT,
 * dir > 0 draws a ">" chevron pointing RIGHT (two thick diagonal strokes that
 * meet at the tip; no vertical spine, so it can never look like a bracket). */
static void draw_nav_button(ep_gfx_t *g, int x, int y, int w, int h, int dir, bool more_on_page)
{
    uint32_t bd = more_on_page ? 0xFF8A3Du : 0x4A5266u;
    ep_gfx_round_rect(g, x, y, w, h, 4, 0x1C2030u, bd, 1);
    float cx = (float)(x + w / 2), cy = (float)(y + h / 2);
    uint32_t fg = 0xFFFFFFu;
    float tip_x  = (dir < 0) ? cx - 4.0f : cx + 4.0f;
    float back_x = (dir < 0) ? cx + 3.5f : cx - 3.5f;
    ep_gfx_thick_line(g, back_x, cy - 6.5f, tip_x, cy, 2.6f, fg, 255);
    ep_gfx_thick_line(g, tip_x, cy, back_x, cy + 6.5f, 2.6f, fg, 255);
}

static void draw_chain_status_strip(ep_gfx_t *g, const ep_lcd_frame_t *f)
{
    const ep_chain_state_t *c = &f->chain;
    bool bypassed = f->state[EP_ST_BYPASS] > 0.5f;
    ep_gfx_fill_rect(g, 0, 0, EP_LCD_W, EP_LCD_STATUS_H, 0x07080Bu);
    ep_gfx_hline(g, 0, EP_LCD_STATUS_H - 1, EP_LCD_W, 0x262A34u);

    int pg = chain_page_of(f);
    int p0 = pg * EP_CHAIN_PAGE_SLOTS;
    int p_end = p0 + EP_CHAIN_PAGE_SLOTS;
    if (p_end > EP_CHAIN_MAX_SLOTS) p_end = EP_CHAIN_MAX_SLOTS;

    /* page arrows: orange outline when the focused effect lives on another page */
    bool focus_before = c->focus_pos < p0;
    bool focus_after = c->focus_pos >= p_end;
    draw_nav_button(g, NAVL_X, PILL_Y, NAV_W, PILL_H, -1, focus_before);
    draw_nav_button(g, NAVR_X, PILL_Y, NAV_W, PILL_H, +1, focus_after);

    for (int pos = p0; pos < p_end; pos++) {
        int vi = pos - p0;
        int e = c->order[pos];
        bool on = c->chain_mode ? (c->enabled[pos] != 0) : (e == c->focus_effect && !bypassed);
        bool focus = (pos == c->focus_pos);
        int x = pill_x(vi);
        uint32_t acc = CHAIN_ACCENT[e];
        uint32_t bg, fg, bd;
        if (on) {
            bg = ep_rgb_mix(0x0A0B0Eu, acc, 0.85f);
            fg = 0x0A0B0Eu;
            bd = ep_rgb_mix(acc, 0xFFFFFFu, 0.25f);
        } else {
            bg = 0x14161Cu;
            fg = 0x5A6274u;
            bd = 0x262A34u;
        }
        if (focus) bd = 0xFFFFFFu;
        ep_gfx_round_rect(g, x, PILL_Y, PILL_W, PILL_H, 4, bg, bd, 1);
        if (focus) ep_gfx_stroke_rect(g, x - 1, PILL_Y - 1, PILL_W + 2, PILL_H + 2, 0xFF8A3Du);
        ep_gfx_text_center(g, x + PILL_W / 2, PILL_Y + 3, ep_sim_effect_short_name(e), fg, 2);
        if (pos < p_end - 1) {
            draw_small_arrow(g, x + PILL_W, PILL_Y + PILL_H / 2, on ? 0x9AA2B8u : 0x3A3F4Cu);
        }
    }

    /* Focused effect name = quick-jump picker button (tap to open the 17-effect grid) */
    char mid[40];
    int fx = c->focus_effect;
    snprintf(mid, sizeof(mid), "%s", ep_sim_effect_name(fx));
    int name_cx = (NAME_X0 + NAME_X1) / 2;
    int name_sc = ep_gfx_text_w(mid, 2) <= (NAME_X1 - NAME_X0 - 16) ? 2 : 1;
    ep_gfx_round_rect(g, NAME_X0, PILL_Y, NAME_X1 - NAME_X0, PILL_H, 4,
                      f->picker_open ? 0x2A2238u : 0x0E1016u,
                      f->picker_open ? 0xFFFFFFu : 0x2C3240u, 1);
    ep_gfx_text_center(g, name_cx - 4, PILL_Y + (name_sc == 2 ? 3 : 7), mid, CHAIN_ACCENT[fx], name_sc);
    /* small caret marks it as a drop-down */
    int caret_x = name_cx - 4 + ep_gfx_text_w(mid, name_sc) / 2 + 5;
    if (caret_x > NAME_X1 - 10) caret_x = NAME_X1 - 10;
    for (int k = 0; k < 4; k++) ep_gfx_hline(g, caret_x - 3 + k, PILL_Y + 8 + k, 7 - 2 * k, 0xC8D0E0u);

    /* Selected effect ON/OFF in the chain (works from the effect's own screen too) */
    bool sel_on = c->enabled[c->focus_pos] != 0;
    ep_gfx_round_rect(g, SEL_X, PILL_Y, SEL_W, PILL_H, 4,
                      sel_on ? 0x1E7A3Au : 0x3A1C1Eu, sel_on ? 0x7CF2A0u : 0xFF7A7Au, 1);
    ep_gfx_text_center(g, SEL_X + SEL_W / 2, PILL_Y + 3, sel_on ? "ON" : "OFF", sel_on ? 0xEFFFF4u : 0xFFB0B0u, 2);

    bool ed = f->chain_editor;
    ep_gfx_round_rect(g, CHAIN_BTN_X, PILL_Y, CHAIN_BTN_W, PILL_H, 4,
                      ed ? 0xF05A28u : 0x1A1D25u, ed ? 0xFFB08Au : 0xF05A28u, 1);
    ep_gfx_text_center(g, CHAIN_BTN_X + CHAIN_BTN_W / 2, PILL_Y + 3, "CHAIN", ed ? 0xFFFFFFu : 0xFFA474u, 2);

    char cpu[16];
    int pct = (int)(c->esp32_cpu_pct + 0.5f);
    snprintf(cpu, sizeof(cpu), "C:%d%%", pct);
    uint32_t cc = pct < 60 ? 0x7AE88Cu : (pct < 85 ? 0xF2B84Bu : 0xFF6B6Bu);
    ep_gfx_round_rect(g, CPU_X, PILL_Y, CPU_W, PILL_H, 4, 0x121820u, 0x353E50u, 1);
    ep_gfx_text_center(g, CPU_X + CPU_W / 2, PILL_Y + (ep_gfx_text_w(cpu, 2) <= CPU_W - 4 ? 3 : 7), cpu, cc,
                       ep_gfx_text_w(cpu, 2) <= CPU_W - 4 ? 2 : 1);

    /* SOLO audition button: bright amber fill + dark text while active */
    ep_gfx_round_rect(g, SOLO_X, PILL_Y, SOLO_W, PILL_H, 4,
                      f->solo ? 0xFFC42Eu : 0x1A1D25u, f->solo ? 0xFFE49Au : 0xB89A3Au, f->solo ? 2 : 1);
    ep_gfx_text_center(g, SOLO_X + SOLO_W / 2, PILL_Y + 3, "SOLO", f->solo ? 0x1A1200u : 0xE8C86Au, 2);

    uint32_t fx_bg = bypassed ? 0x351B1Bu : 0x153620u;
    uint32_t fx_fg = bypassed ? 0xFF6B6Bu : 0x58F287u;
    ep_gfx_round_rect(g, MST_X, PILL_Y, MST_W, MST_W > 0 ? PILL_H : PILL_H, 4, fx_bg, fx_fg, 1);
    ep_gfx_text_center(g, MST_X + MST_W / 2, PILL_Y + 3, bypassed ? "BYPASS" : "FX ON", fx_fg, 2);
}

static void draw_flow_arrow(ep_gfx_t *g, int x0, int x1, int cy, uint32_t col)
{
    if (x1 - x0 < 3) return;
    ep_gfx_hline(g, x0, cy, x1 - x0 - 2, col);
    ep_gfx_line(g, (float)(x1 - 4), (float)(cy - 3), (float)(x1 - 1), (float)cy, col, 255);
    ep_gfx_line(g, (float)(x1 - 4), (float)(cy + 3), (float)(x1 - 1), (float)cy, col, 255);
}

static void draw_chain_editor(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    const ep_chain_state_t *c = &f->chain;
    ep_gfx_fill_rect(g, vp.x, vp.y, vp.w, vp.h, 0x06070Au);
    for (int y = vp.y + 6; y < vp.y + vp.h; y += 12)
        for (int x = 6; x < vp.w; x += 12)
            ep_gfx_pixel(g, x, y, 0x12141Au);

    int pg = chain_page_of(f);
    int p0 = pg * EP_CHAIN_PAGE_SLOTS;
    int p_end = p0 + EP_CHAIN_PAGE_SLOTS;
    if (p_end > EP_CHAIN_MAX_SLOTS) p_end = EP_CHAIN_MAX_SLOTS;
    int vis_n = p_end - p0;

    const int cy = ED_Y + 32;
    draw_nav_button(g, ED_LX, ED_Y, ED_NAV_W, ED_H, -1, pg > 0);
    draw_nav_button(g, ED_RX, ED_Y, ED_NAV_W, ED_H, +1, pg < EP_CHAIN_PAGES - 1);

    if (p0 == 0) ep_gfx_text_center(g, 26, cy - 3, "", 0xB8C0D0u, 1);

    for (int pos = p0; pos < p_end; pos++) {
        int vi = pos - p0;
        int e = c->order[pos];
        bool on = c->enabled[pos] != 0;
        bool focus = pos == c->focus_pos;
        int x = card_x(vi);
        uint32_t acc = CHAIN_ACCENT[e];

        if (on) ep_gfx_radial_glow(g, (float)(x + ED_CARD_W / 2), (float)(ED_Y + 26), 38.0f, acc, 50);
        uint32_t bg = on ? ep_rgb_mix(0x0C0E13u, acc, 0.16f) : 0x101218u;
        uint32_t bd = on ? acc : 0x2C303Au;
        ep_gfx_round_rect(g, x, ED_Y, ED_CARD_W, ED_H, 5, bg, bd, on ? 2 : 1);
        if (focus) {
            ep_gfx_stroke_rect(g, x - 2, ED_Y - 2, ED_CARD_W + 4, ED_H + 4, 0xFFFFFFu);
            ep_gfx_fill_rect(g, x + ED_CARD_W / 2 - 14, ED_Y - 3, 28, 2, 0xFF8A3Du);
        }

        char num[16];
        snprintf(num, sizeof(num), "%d", pos + 1);
        ep_gfx_text(g, x + 5, ED_Y + 4, num, on ? 0xD8DEEBu : 0x5A6070u, 2);
        float lx = (float)(x + ED_CARD_W - 11), ly = (float)(ED_Y + 10);
        if (on) {
            ep_gfx_radial_glow(g, lx, ly, 8.0f, acc, 200);
            ep_gfx_fill_circle(g, lx, ly, 4.0f, ep_rgb_mix(acc, 0xFFFFFFu, 0.35f), 255);
        } else {
            ep_gfx_fill_circle(g, lx, ly, 4.0f, 0x23262Eu, 255);
            ep_gfx_stroke_circle(g, lx, ly, 4.0f, 1.0f, 0x3A3F4Cu, 255);
        }

        ep_gfx_text_center(g, x + ED_CARD_W / 2, ED_Y + 12, ep_sim_effect_short_name(e), on ? acc : 0x5C6373u, 3);
        /* ON/OFF badge = the ONLY place a tap toggles the slot */
        ep_gfx_round_rect(g, x + 15, ED_BADGE_Y, 58, ED_BADGE_H, 4, on ? acc : 0x1A1D24u, on ? acc : 0x3A3F4Cu, 1);
        ep_gfx_text_center(g, x + ED_CARD_W / 2, ED_BADGE_Y + 2, on ? "ON" : "OFF", on ? 0x08090Cu : 0x7A8090u, 2);

        bool can_l = pos > 0, can_r = pos < EP_CHAIN_MAX_SLOTS - 1;
        ep_gfx_round_rect(g, x + 3, ED_BTN_Y, 22, ED_BTN_H, 3, 0x1A1D25u, can_l ? 0x7A8296u : 0x2A2E38u, 1);
        ep_gfx_text_center(g, x + 14, ED_BTN_Y + 2, "<", can_l ? 0xFFFFFFu : 0x3A3F4Cu, 2);

        ep_gfx_round_rect(g, x + 26, ED_BTN_Y, 36, ED_BTN_H, 3, focus ? 0x3A2418u : 0x1A1D25u, focus ? 0xFF8A3Du : 0x4A5060u, 1);
        ep_gfx_text_center(g, x + 44, ED_BTN_Y + 6, "EDIT", focus ? 0xFFB08Au : 0xC8D0E0u, 1);

        ep_gfx_round_rect(g, x + ED_CARD_W - 25, ED_BTN_Y, 22, ED_BTN_H, 3, 0x1A1D25u, can_r ? 0x7A8296u : 0x2A2E38u, 1);
        ep_gfx_text_center(g, x + ED_CARD_W - 14, ED_BTN_Y + 2, ">", can_r ? 0xFFFFFFu : 0x3A3F4Cu, 2);

        if (pos < p_end - 1) {
            int nx = card_x(vi + 1);
            draw_flow_arrow(g, x + ED_CARD_W + 2, nx - 2, cy, on ? ep_rgb_mix(acc, 0xFFFFFFu, 0.25f) : 0x4A5060u);
        }
    }
    (void)vis_n;

    /* footer: "n/17 ON" | page tabs 1-6 / 7-12 / 13-17 | CPU | KNOB */
    int fy = vp.y + vp.h - TAB_Y_OFF;
    ep_gfx_hline(g, 0, fy - 1, EP_LCD_W, 0x242934u);
    char buf[48];
    snprintf(buf, sizeof(buf), "%d/%d ON", c->active_count, EP_CHAIN_MAX_SLOTS);
    ep_gfx_text(g, 6, fy + 2, buf, 0xECEEF2u, 2);
    ep_gfx_text(g, 106, fy + 2, "PAGE", 0x8A93A8u, 2);
    for (int k = 0; k < EP_CHAIN_PAGES; k++) {
        int a = k * EP_CHAIN_PAGE_SLOTS + 1;
        int b = a + EP_CHAIN_PAGE_SLOTS - 1;
        if (b > EP_CHAIN_MAX_SLOTS) b = EP_CHAIN_MAX_SLOTS;
        bool sel = (k == pg);
        bool has_focus = (c->focus_pos / EP_CHAIN_PAGE_SLOTS) == k;
        snprintf(buf, sizeof(buf), "%d-%d", a, b);
        ep_gfx_round_rect(g, tab_x(k), fy + 1, TAB_W, 18, 4,
                          sel ? 0xF05A28u : 0x161922u, sel ? 0xFFB08Au : (has_focus ? 0xFFFFFFu : 0x3A4152u), 1);
        ep_gfx_text_center(g, tab_x(k) + TAB_W / 2, fy + 3, buf, sel ? 0xFFFFFFu : 0xC8D0E0u, 2);
    }
    snprintf(buf, sizeof(buf), "CPU %d%%", (int)(c->esp32_cpu_pct + 0.5f));
    ep_gfx_text(g, 384, fy + 2, buf, 0x7AE88Cu, 2);
    snprintf(buf, sizeof(buf), "KNOB:%s", ep_sim_effect_short_name(c->focus_effect));
    ep_gfx_text_right(g, 634, fy + 2, buf, CHAIN_ACCENT[c->focus_effect], 2);
}

/* Quick-jump effect picker: all 17 effects in a 6 x 3 grid of tiles (chain order). */
#define PK_COLS 6
#define PK_X0   4
#define PK_W    102
#define PK_PX   106
#define PK_H    32
#define PK_PY   34

static void picker_tile(int vi, ep_rect_t vp, int *x, int *y)
{
    *x = PK_X0 + (vi % PK_COLS) * PK_PX;
    *y = vp.y + 2 + (vi / PK_COLS) * PK_PY;
}

static void draw_effect_picker(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)
{
    const ep_chain_state_t *c = &f->chain;
    ep_gfx_fill_rect(g, vp.x, vp.y, vp.w, vp.h, 0x06070Au);
    for (int pos = 0; pos < EP_CHAIN_MAX_SLOTS; pos++) {
        int e = c->order[pos];
        bool on = c->chain_mode ? (c->enabled[pos] != 0) : (e == c->focus_effect);
        bool focus = (pos == c->focus_pos);
        int x, y;
        picker_tile(pos, vp, &x, &y);
        uint32_t acc = CHAIN_ACCENT[e];
        ep_gfx_round_rect(g, x, y, PK_W, PK_H, 5,
                          on ? ep_rgb_mix(0x0C0E13u, acc, 0.22f) : 0x11141Bu,
                          focus ? 0xFFFFFFu : (on ? acc : 0x2C303Au), focus ? 2 : 1);
        if (focus) ep_gfx_stroke_rect(g, x - 1, y - 1, PK_W + 2, PK_H + 2, 0xFF8A3Du);
        char num[16];
        snprintf(num, sizeof(num), "%d", pos + 1);
        ep_gfx_text(g, x + 4, y + 3, num, 0x7A8296u, 1);
        const char *nm = ep_sim_effect_name(e);
        int sc = ep_gfx_text_w(nm, 2) <= PK_W - 30 ? 2 : 1;
        ep_gfx_text_center(g, x + PK_W / 2 + 7, y + (sc == 2 ? 3 : 6), nm, focus ? 0xFFFFFFu : (on ? acc : 0xB8C0D0u), sc);
        ep_gfx_text_center(g, x + PK_W / 2, y + 19, ep_sim_effect_short_name(e), on ? acc : 0x6A7284u, 1);
    }
}

ep_lcd_hit_kind_t ep_lcd_hit_test(const ep_lcd_frame_t *f, int x, int y, int *index)
{
    if (index) *index = -1;
    int pg = chain_page_of(f);
    int p0 = pg * EP_CHAIN_PAGE_SLOTS;
    int p_end = p0 + EP_CHAIN_PAGE_SLOTS;
    if (p_end > EP_CHAIN_MAX_SLOTS) p_end = EP_CHAIN_MAX_SLOTS;

    if (y >= 0 && y < EP_LCD_STATUS_H) {
        if (x >= CHAIN_BTN_X - 1 && x < CHAIN_BTN_X + CHAIN_BTN_W + 1) return EP_LCD_HIT_CHAIN_BTN;
        if (x >= SEL_X - 1 && x < SEL_X + SEL_W + 1) return EP_LCD_HIT_SEL_TOGGLE;
        if (x >= SOLO_X - 1 && x < SOLO_X + SOLO_W + 1) return EP_LCD_HIT_SOLO;
        if (x >= MST_X - 1) return EP_LCD_HIT_MASTER;
        if (x >= NAVL_X - 2 && x < PILL_X0 - 1) return EP_LCD_HIT_PAGE_PREV;
        if (x >= NAVR_X - 1 && x < NAVR_X + NAV_W + 2) return EP_LCD_HIT_PAGE_NEXT;
        if (x >= NAME_X0 && x < NAME_X1) return EP_LCD_HIT_NAME;
        for (int pos = p0; pos < p_end; pos++) {
            int vi = pos - p0;
            if (x >= pill_x(vi) - 1 && x < pill_x(vi) + PILL_W + 2) {
                if (index) *index = pos;
                return EP_LCD_HIT_PILL;
            }
        }
        return EP_LCD_HIT_NONE;
    }

    ep_ui_layout_t layout = { true, true };
    ep_rect_t vp = ep_ui_viewport(&layout);

    if (f->picker_open) {
        if (y < vp.y || y >= vp.y + vp.h) return EP_LCD_HIT_NONE;
        for (int pos = 0; pos < EP_CHAIN_MAX_SLOTS; pos++) {
            int tx, ty;
            picker_tile(pos, vp, &tx, &ty);
            if (x >= tx - 1 && x < tx + PK_W + 2 && y >= ty - 1 && y < ty + PK_H + 1) {
                if (index) *index = pos;
                return EP_LCD_HIT_PICK_FX;
            }
        }
        return EP_LCD_HIT_NONE;
    }

    if (!f->chain_editor) return EP_LCD_HIT_NONE;

    int fy = vp.y + vp.h - TAB_Y_OFF;
    if (y >= fy - 1) {
        for (int k = 0; k < EP_CHAIN_PAGES; k++) {
            if (x >= tab_x(k) - 2 && x < tab_x(k) + TAB_W + 2) {
                if (index) *index = k;
                return EP_LCD_HIT_PAGE_TAB;
            }
        }
        return EP_LCD_HIT_NONE;
    }
    if (y < ED_Y - 3 || y >= ED_Y + ED_H + 3) return EP_LCD_HIT_NONE;
    if (x < ED_LX + ED_NAV_W + 2) return EP_LCD_HIT_PAGE_PREV;
    if (x >= ED_RX - 2) return EP_LCD_HIT_PAGE_NEXT;

    for (int pos = p0; pos < p_end; pos++) {
        int vi = pos - p0;
        int cx = card_x(vi);
        if (x < cx - 2 || x >= cx + ED_CARD_W + 2) continue;
        if (index) *index = pos;
        if (y >= ED_BTN_Y - 2) {
            int rx = x - cx;
            if (rx < 26) return EP_LCD_HIT_SLOT_LEFT;
            if (rx < 63) return EP_LCD_HIT_SLOT_EDIT;
            return EP_LCD_HIT_SLOT_RIGHT;
        }
        if (y >= ED_BADGE_Y - 1 && y < ED_BADGE_Y + ED_BADGE_H + 1 &&
            x >= cx + 12 && x < cx + 76) return EP_LCD_HIT_SLOT_TOGGLE;
        return EP_LCD_HIT_SLOT_SELECT;
    }
    return EP_LCD_HIT_NONE;
}
