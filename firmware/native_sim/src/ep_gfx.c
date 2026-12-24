/**
 * @file ep_gfx.c
 * @brief C11 software 2D graphics library + OS/SDK LCD strip renderers
 *        (ep_sdk_draw_status_strip, ep_sdk_draw_pot_bar) for esp-pedal.
 * License: MIT
 */
#include "ep_gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

uint32_t ep_rgb(uint32_t hex)
{
    return 0xFF000000u | (hex & 0xFFFFFFu);
}

uint32_t ep_rgb_mix(uint32_t c0, uint32_t c1, float t)
{
    t = clampf(t, 0.0f, 1.0f);
    int r0 = (int)((c0 >> 16) & 0xFFu), g0 = (int)((c0 >> 8) & 0xFFu), b0 = (int)(c0 & 0xFFu);
    int r1 = (int)((c1 >> 16) & 0xFFu), g1 = (int)((c1 >> 8) & 0xFFu), b1 = (int)(c1 & 0xFFu);
    int r = r0 + (int)((float)(r1 - r0) * t);
    int g = g0 + (int)((float)(g1 - g0) * t);
    int b = b0 + (int)((float)(b1 - b0) * t);
    return 0xFF000000u | ((uint32_t)clampi(r, 0, 255) << 16) |
           ((uint32_t)clampi(g, 0, 255) << 8) | (uint32_t)clampi(b, 0, 255);
}

uint32_t ep_rgb_scale(uint32_t hex, float s)
{
    int r = (int)((float)((hex >> 16) & 0xFFu) * s);
    int g = (int)((float)((hex >> 8) & 0xFFu) * s);
    int b = (int)((float)(hex & 0xFFu) * s);
    return 0xFF000000u | ((uint32_t)clampi(r, 0, 255) << 16) |
           ((uint32_t)clampi(g, 0, 255) << 8) | (uint32_t)clampi(b, 0, 255);
}

static inline uint32_t blend_argb(uint32_t dst, uint32_t src_hex, uint8_t a)
{
    if (a == 255) return 0xFF000000u | (src_hex & 0xFFFFFFu);
    if (a == 0) return dst;
    uint32_t inv = 255u - (uint32_t)a;
    uint32_t sr = (src_hex >> 16) & 0xFFu;
    uint32_t sg = (src_hex >> 8) & 0xFFu;
    uint32_t sb = src_hex & 0xFFu;
    uint32_t dr = (dst >> 16) & 0xFFu;
    uint32_t dg = (dst >> 8) & 0xFFu;
    uint32_t db = dst & 0xFFu;
    uint32_t r = (sr * a + dr * inv) / 255u;
    uint32_t g = (sg * a + dg * inv) / 255u;
    uint32_t b = (sb * a + db * inv) / 255u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void ep_gfx_init(ep_gfx_t *g, uint32_t *fb, int w, int h)
{
    g->fb = fb;
    g->w = w;
    g->h = h;
    ep_gfx_reset_clip(g);
}

void ep_gfx_set_clip(ep_gfx_t *g, int x, int y, int w, int h)
{
    g->clip_x0 = clampi(x, 0, g->w);
    g->clip_y0 = clampi(y, 0, g->h);
    g->clip_x1 = clampi(x + w, 0, g->w);
    g->clip_y1 = clampi(y + h, 0, g->h);
}

void ep_gfx_reset_clip(ep_gfx_t *g)
{
    g->clip_x0 = 0;
    g->clip_y0 = 0;
    g->clip_x1 = g->w;
    g->clip_y1 = g->h;
}

void ep_gfx_clear(ep_gfx_t *g, uint32_t hex)
{
    uint32_t c = ep_rgb(hex);
    int n = g->w * g->h;
    for (int i = 0; i < n; i++) g->fb[i] = c;
}

void ep_gfx_pixel(ep_gfx_t *g, int x, int y, uint32_t hex)
{
    if (x < g->clip_x0 || x >= g->clip_x1 || y < g->clip_y0 || y >= g->clip_y1) return;
    g->fb[y * g->w + x] = ep_rgb(hex);
}

void ep_gfx_pixel_a(ep_gfx_t *g, int x, int y, uint32_t hex, uint8_t alpha)
{
    if (alpha == 0) return;
    if (x < g->clip_x0 || x >= g->clip_x1 || y < g->clip_y0 || y >= g->clip_y1) return;
    uint32_t *p = &g->fb[y * g->w + x];
    *p = blend_argb(*p, hex, alpha);
}

void ep_gfx_fill_rect(ep_gfx_t *g, int x, int y, int w, int h, uint32_t hex)
{
    int x0 = clampi(x, g->clip_x0, g->clip_x1);
    int y0 = clampi(y, g->clip_y0, g->clip_y1);
    int x1 = clampi(x + w, g->clip_x0, g->clip_x1);
    int y1 = clampi(y + h, g->clip_y0, g->clip_y1);
    uint32_t c = ep_rgb(hex);
    for (int py = y0; py < y1; py++) {
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) row[px] = c;
    }
}

void ep_gfx_fill_rect_a(ep_gfx_t *g, int x, int y, int w, int h, uint32_t hex, uint8_t alpha)
{
    if (alpha == 0) return;
    if (alpha == 255) { ep_gfx_fill_rect(g, x, y, w, h, hex); return; }
    int x0 = clampi(x, g->clip_x0, g->clip_x1);
    int y0 = clampi(y, g->clip_y0, g->clip_y1);
    int x1 = clampi(x + w, g->clip_x0, g->clip_x1);
    int y1 = clampi(y + h, g->clip_y0, g->clip_y1);
    for (int py = y0; py < y1; py++) {
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) {
            row[px] = blend_argb(row[px], hex, alpha);
        }
    }
}

void ep_gfx_stroke_rect(ep_gfx_t *g, int x, int y, int w, int h, uint32_t hex)
{
    if (w <= 0 || h <= 0) return;
    ep_gfx_hline(g, x, y, w, hex);
    ep_gfx_hline(g, x, y + h - 1, w, hex);
    ep_gfx_vline(g, x, y, h, hex);
    ep_gfx_vline(g, x + w - 1, y, h, hex);
}

void ep_gfx_grad_v(ep_gfx_t *g, int x, int y, int w, int h, uint32_t top_hex, uint32_t bot_hex)
{
    if (w <= 0 || h <= 0) return;
    int x0 = clampi(x, g->clip_x0, g->clip_x1);
    int x1 = clampi(x + w, g->clip_x0, g->clip_x1);
    int y0 = clampi(y, g->clip_y0, g->clip_y1);
    int y1 = clampi(y + h, g->clip_y0, g->clip_y1);
    for (int py = y0; py < y1; py++) {
        float t = (h > 1) ? (float)(py - y) / (float)(h - 1) : 0.0f;
        uint32_t c = ep_rgb_mix(top_hex, bot_hex, t);
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) row[px] = c;
    }
}

void ep_gfx_round_rect(ep_gfx_t *g, int x, int y, int w, int h, int r, uint32_t fill_hex, uint32_t border_hex, int border_px)
{
    if (w <= 0 || h <= 0) return;
    if (r < 0) r = 0;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    float rf = (float)r;
    float ri = (float)(r > border_px ? r - border_px : 0);

    int x0 = clampi(x, g->clip_x0, g->clip_x1);
    int y0 = clampi(y, g->clip_y0, g->clip_y1);
    int x1 = clampi(x + w, g->clip_x0, g->clip_x1);
    int y1 = clampi(y + h, g->clip_y0, g->clip_y1);

    for (int py = y0; py < y1; py++) {
        int dy = py - y;
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) {
            int dx = px - x;
            int cx = 0, cy = 0;
            if (dx < r) cx = r - dx;
            else if (dx >= w - r) cx = dx - (w - r - 1);
            if (dy < r) cy = r - dy;
            else if (dy >= h - r) cy = dy - (h - r - 1);

            if (cx > 0 && cy > 0) {
                float d = sqrtf((float)(cx * cx + cy * cy));
                if (d > rf + 0.5f) continue;
                if (d > rf - 0.5f) {
                    float cov = clampf(rf + 0.5f - d, 0.0f, 1.0f);
                    uint32_t col = (border_px > 0) ? border_hex : fill_hex;
                    row[px] = blend_argb(row[px], col, (uint8_t)(cov * 255.0f));
                } else if (border_px > 0 && d >= ri) {
                    row[px] = ep_rgb(border_hex);
                } else {
                    row[px] = ep_rgb(fill_hex);
                }
            } else {
                bool is_b = (border_px > 0) &&
                            (dx < border_px || dx >= w - border_px || dy < border_px || dy >= h - border_px);
                row[px] = ep_rgb(is_b ? border_hex : fill_hex);
            }
        }
    }
}

void ep_gfx_round_rect_a(ep_gfx_t *g, int x, int y, int w, int h, int r, uint32_t fill_hex, uint8_t alpha)
{
    if (w <= 0 || h <= 0 || alpha == 0) return;
    if (r < 0) r = 0;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    float rf = (float)r;

    int x0 = clampi(x, g->clip_x0, g->clip_x1);
    int y0 = clampi(y, g->clip_y0, g->clip_y1);
    int x1 = clampi(x + w, g->clip_x0, g->clip_x1);
    int y1 = clampi(y + h, g->clip_y0, g->clip_y1);

    for (int py = y0; py < y1; py++) {
        int dy = py - y;
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) {
            int dx = px - x;
            int cx = 0, cy = 0;
            if (dx < r) cx = r - dx;
            else if (dx >= w - r) cx = dx - (w - r - 1);
            if (dy < r) cy = r - dy;
            else if (dy >= h - r) cy = dy - (h - r - 1);
            if (cx > 0 && cy > 0) {
                float d = sqrtf((float)(cx * cx + cy * cy));
                if (d > rf + 0.5f) continue;
                float cov = clampf(rf + 0.5f - d, 0.0f, 1.0f);
                row[px] = blend_argb(row[px], fill_hex, (uint8_t)((float)alpha * cov));
            } else {
                row[px] = blend_argb(row[px], fill_hex, alpha);
            }
        }
    }
}

void ep_gfx_hline(ep_gfx_t *g, int x, int y, int len, uint32_t hex)
{
    if (y < g->clip_y0 || y >= g->clip_y1 || len <= 0) return;
    int x0 = clampi(x, g->clip_x0, g->clip_x1);
    int x1 = clampi(x + len, g->clip_x0, g->clip_x1);
    uint32_t c = ep_rgb(hex);
    uint32_t *row = &g->fb[y * g->w];
    for (int px = x0; px < x1; px++) row[px] = c;
}

void ep_gfx_vline(ep_gfx_t *g, int x, int y, int len, uint32_t hex)
{
    if (x < g->clip_x0 || x >= g->clip_x1 || len <= 0) return;
    int y0 = clampi(y, g->clip_y0, g->clip_y1);
    int y1 = clampi(y + len, g->clip_y0, g->clip_y1);
    uint32_t c = ep_rgb(hex);
    for (int py = y0; py < y1; py++) g->fb[py * g->w + x] = c;
}

void ep_gfx_line(ep_gfx_t *g, float x0, float y0, float x1, float y1, uint32_t hex, uint8_t alpha)
{
    float dx = x1 - x0;
    float dy = y1 - y0;
    float steps = fmaxf(fabsf(dx), fabsf(dy));
    if (steps < 0.001f) {
        ep_gfx_pixel_a(g, (int)roundf(x0), (int)roundf(y0), hex, alpha);
        return;
    }
    int n = (int)ceilf(steps);
    float sx = dx / (float)n;
    float sy = dy / (float)n;
    float x = x0, y = y0;
    for (int i = 0; i <= n; i++) {
        int ix = (int)floorf(x);
        int iy = (int)floorf(y);
        float fx = x - (float)ix;
        float fy = y - (float)iy;
        uint8_t a00 = (uint8_t)((float)alpha * (1.0f - fx) * (1.0f - fy));
        uint8_t a10 = (uint8_t)((float)alpha * fx * (1.0f - fy));
        uint8_t a01 = (uint8_t)((float)alpha * (1.0f - fx) * fy);
        uint8_t a11 = (uint8_t)((float)alpha * fx * fy);
        ep_gfx_pixel_a(g, ix,     iy,     hex, a00);
        ep_gfx_pixel_a(g, ix + 1, iy,     hex, a10);
        ep_gfx_pixel_a(g, ix,     iy + 1, hex, a01);
        ep_gfx_pixel_a(g, ix + 1, iy + 1, hex, a11);
        x += sx;
        y += sy;
    }
}

void ep_gfx_thick_line(ep_gfx_t *g, float x0, float y0, float x1, float y1, float thickness, uint32_t hex, uint8_t alpha)
{
    if (thickness <= 1.1f) {
        ep_gfx_line(g, x0, y0, x1, y1, hex, alpha);
        return;
    }
    float r = thickness * 0.5f;
    int bx0 = clampi((int)floorf(fminf(x0, x1) - r - 1.0f), g->clip_x0, g->clip_x1);
    int bx1 = clampi((int)ceilf(fmaxf(x0, x1) + r + 1.0f),  g->clip_x0, g->clip_x1);
    int by0 = clampi((int)floorf(fminf(y0, y1) - r - 1.0f), g->clip_y0, g->clip_y1);
    int by1 = clampi((int)ceilf(fmaxf(y0, y1) + r + 1.0f),  g->clip_y0, g->clip_y1);

    float vx = x1 - x0;
    float vy = y1 - y0;
    float len2 = vx * vx + vy * vy;

    for (int py = by0; py < by1; py++) {
        uint32_t *row = &g->fb[py * g->w];
        for (int px = bx0; px < bx1; px++) {
            float wx = (float)px - x0;
            float wy = (float)py - y0;
            float t = (len2 > 1e-6f) ? clampf((wx * vx + wy * vy) / len2, 0.0f, 1.0f) : 0.0f;
            float dx = wx - t * vx;
            float dy = wy - t * vy;
            float d = sqrtf(dx * dx + dy * dy);
            if (d <= r + 0.6f) {
                float cov = clampf((r + 0.6f - d) / 1.2f, 0.0f, 1.0f);
                row[px] = blend_argb(row[px], hex, (uint8_t)((float)alpha * cov));
            }
        }
    }
}

void ep_gfx_fill_circle(ep_gfx_t *g, float cx, float cy, float r, uint32_t hex, uint8_t alpha)
{
    if (r <= 0.0f || alpha == 0) return;
    int x0 = clampi((int)floorf(cx - r - 1.0f), g->clip_x0, g->clip_x1);
    int x1 = clampi((int)ceilf(cx + r + 1.0f),  g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - r - 1.0f), g->clip_y0, g->clip_y1);
    int y1 = clampi((int)ceilf(cy + r + 1.0f),  g->clip_y0, g->clip_y1);
    for (int py = y0; py < y1; py++) {
        float dy = (float)py - cy;
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) {
            float dx = (float)px - cx;
            float d = sqrtf(dx * dx + dy * dy);
            if (d <= r + 0.5f) {
                float cov = clampf(r + 0.5f - d, 0.0f, 1.0f);
                row[px] = blend_argb(row[px], hex, (uint8_t)((float)alpha * cov));
            }
        }
    }
}

void ep_gfx_stroke_circle(ep_gfx_t *g, float cx, float cy, float r, float thickness, uint32_t hex, uint8_t alpha)
{
    if (r <= 0.0f || thickness <= 0.0f || alpha == 0) return;
    float hr = thickness * 0.5f;
    int x0 = clampi((int)floorf(cx - r - hr - 1.0f), g->clip_x0, g->clip_x1);
    int x1 = clampi((int)ceilf(cx + r + hr + 1.0f),  g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - r - hr - 1.0f), g->clip_y0, g->clip_y1);
    int y1 = clampi((int)ceilf(cy + r + hr + 1.0f),  g->clip_y0, g->clip_y1);
    for (int py = y0; py < y1; py++) {
        float dy = (float)py - cy;
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) {
            float dx = (float)px - cx;
            float d = fabsf(sqrtf(dx * dx + dy * dy) - r);
            if (d <= hr + 0.5f) {
                float cov = clampf(hr + 0.5f - d, 0.0f, 1.0f);
                row[px] = blend_argb(row[px], hex, (uint8_t)((float)alpha * cov));
            }
        }
    }
}

void ep_gfx_radial_glow(ep_gfx_t *g, float cx, float cy, float r, uint32_t hex, uint8_t max_alpha)
{
    if (r <= 0.0f || max_alpha == 0) return;
    int x0 = clampi((int)floorf(cx - r), g->clip_x0, g->clip_x1);
    int x1 = clampi((int)ceilf(cx + r),  g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - r), g->clip_y0, g->clip_y1);
    int y1 = clampi((int)ceilf(cy + r),  g->clip_y0, g->clip_y1);
    for (int py = y0; py < y1; py++) {
        float dy = (float)py - cy;
        uint32_t *row = &g->fb[py * g->w];
        for (int px = x0; px < x1; px++) {
            float dx = (float)px - cx;
            float d = sqrtf(dx * dx + dy * dy) / r;
            if (d < 1.0f) {
                float fall = (1.0f - d) * (1.0f - d);
                row[px] = blend_argb(row[px], hex, (uint8_t)((float)max_alpha * fall));
            }
        }
    }
}

void ep_gfx_arc(ep_gfx_t *g, float cx, float cy, float r, float thickness, float a0_deg, float a1_deg, uint32_t hex, uint8_t alpha)
{
    float span = a1_deg - a0_deg;
    if (fabsf(span) < 0.1f) return;
    int segs = (int)ceilf(fabsf(span) / 4.0f);
    if (segs < 4) segs = 4;
    const float d2r = (float)(EP_PI / 180.0);
    float px = cx + cosf(a0_deg * d2r) * r;
    float py = cy + sinf(a0_deg * d2r) * r;
    for (int i = 1; i <= segs; i++) {
        float a = (a0_deg + span * ((float)i / (float)segs)) * d2r;
        float nx = cx + cosf(a) * r;
        float ny = cy + sinf(a) * r;
        ep_gfx_thick_line(g, px, py, nx, ny, thickness, hex, alpha);
        px = nx;
        py = ny;
    }
}

void ep_gfx_blit(ep_gfx_t *g, int dx, int dy, const uint32_t *src, int sw, int sh)
{
    for (int y = 0; y < sh; y++) {
        int py = dy + y;
        if (py < g->clip_y0 || py >= g->clip_y1) continue;
        uint32_t *dst_row = &g->fb[py * g->w];
        const uint32_t *src_row = &src[y * sw];
        for (int x = 0; x < sw; x++) {
            int px = dx + x;
            if (px < g->clip_x0 || px >= g->clip_x1) continue;
            dst_row[px] = src_row[x];
        }
    }
}

/* =========================================================================
 * Crisp 5x7 ASCII Bitmap Font (32..126), column-major 5 bytes per glyph
 * ========================================================================= */
static const uint8_t FONT5X7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* 32 ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* 33 '!' */
    {0x00,0x07,0x00,0x07,0x00}, /* 34 '"' */
    {0x14,0x7F,0x14,0x7F,0x14}, /* 35 '#' */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* 36 '$' */
    {0x23,0x13,0x08,0x64,0x62}, /* 37 '%' */
    {0x36,0x49,0x55,0x22,0x50}, /* 38 '&' */
    {0x00,0x05,0x03,0x00,0x00}, /* 39 ''' */
    {0x00,0x1C,0x22,0x41,0x00}, /* 40 '(' */
    {0x00,0x41,0x22,0x1C,0x00}, /* 41 ')' */
    {0x14,0x08,0x3E,0x08,0x14}, /* 42 '*' */
    {0x08,0x08,0x3E,0x08,0x08}, /* 43 '+' */
    {0x00,0x50,0x30,0x00,0x00}, /* 44 ',' */
    {0x08,0x08,0x08,0x08,0x08}, /* 45 '-' */
    {0x00,0x60,0x60,0x00,0x00}, /* 46 '.' */
    {0x20,0x10,0x08,0x04,0x02}, /* 47 '/' */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 48 '0' */
    {0x00,0x42,0x7F,0x40,0x00}, /* 49 '1' */
    {0x42,0x61,0x51,0x49,0x46}, /* 50 '2' */
    {0x21,0x41,0x45,0x4B,0x31}, /* 51 '3' */
    {0x18,0x14,0x12,0x7F,0x10}, /* 52 '4' */
    {0x27,0x45,0x45,0x45,0x39}, /* 53 '5' */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 54 '6' */
    {0x01,0x71,0x09,0x05,0x03}, /* 55 '7' */
    {0x36,0x49,0x49,0x49,0x36}, /* 56 '8' */
    {0x06,0x49,0x49,0x29,0x1E}, /* 57 '9' */
    {0x00,0x36,0x36,0x00,0x00}, /* 58 ':' */
    {0x00,0x56,0x36,0x00,0x00}, /* 59 ';' */
    {0x08,0x14,0x22,0x41,0x00}, /* 60 '<' */
    {0x14,0x14,0x14,0x14,0x14}, /* 61 '=' */
    {0x00,0x41,0x22,0x14,0x08}, /* 62 '>' */
    {0x02,0x01,0x51,0x09,0x06}, /* 63 '?' */
    {0x32,0x49,0x79,0x41,0x3E}, /* 64 '@' */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 65 'A' */
    {0x7F,0x49,0x49,0x49,0x36}, /* 66 'B' */
    {0x3E,0x41,0x41,0x41,0x22}, /* 67 'C' */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 68 'D' */
    {0x7F,0x49,0x49,0x49,0x41}, /* 69 'E' */
    {0x7F,0x09,0x09,0x09,0x01}, /* 70 'F' */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 71 'G' */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 72 'H' */
    {0x00,0x41,0x7F,0x41,0x00}, /* 73 'I' */
    {0x20,0x40,0x41,0x3F,0x01}, /* 74 'J' */
    {0x7F,0x08,0x14,0x22,0x41}, /* 75 'K' */
    {0x7F,0x40,0x40,0x40,0x40}, /* 76 'L' */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 77 'M' */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 78 'N' */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 79 'O' */
    {0x7F,0x09,0x09,0x09,0x06}, /* 80 'P' */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 81 'Q' */
    {0x7F,0x09,0x19,0x29,0x46}, /* 82 'R' */
    {0x46,0x49,0x49,0x49,0x31}, /* 83 'S' */
    {0x01,0x01,0x7F,0x01,0x01}, /* 84 'T' */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 85 'U' */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 86 'V' */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 87 'W' */
    {0x63,0x14,0x08,0x14,0x63}, /* 88 'X' */
    {0x07,0x08,0x70,0x08,0x07}, /* 89 'Y' */
    {0x61,0x51,0x49,0x45,0x43}, /* 90 'Z' */
    {0x00,0x7F,0x41,0x41,0x00}, /* 91 '[' */
    {0x02,0x04,0x08,0x10,0x20}, /* 92 '\' */
    {0x00,0x41,0x41,0x7F,0x00}, /* 93 ']' */
    {0x04,0x02,0x01,0x02,0x04}, /* 94 '^' */
    {0x40,0x40,0x40,0x40,0x40}, /* 95 '_' */
    {0x00,0x01,0x02,0x04,0x00}, /* 96 '`' */
    {0x20,0x54,0x54,0x54,0x78}, /* 97 'a' */
    {0x7F,0x48,0x44,0x44,0x38}, /* 98 'b' */
    {0x38,0x44,0x44,0x44,0x20}, /* 99 'c' */
    {0x38,0x44,0x44,0x48,0x7F}, /* 100 'd' */
    {0x38,0x54,0x54,0x54,0x18}, /* 101 'e' */
    {0x08,0x7E,0x09,0x01,0x02}, /* 102 'f' */
    {0x0C,0x52,0x52,0x52,0x3E}, /* 103 'g' */
    {0x7F,0x08,0x04,0x04,0x78}, /* 104 'h' */
    {0x00,0x44,0x7D,0x40,0x00}, /* 105 'i' */
    {0x20,0x40,0x44,0x3D,0x00}, /* 106 'j' */
    {0x7F,0x10,0x28,0x44,0x00}, /* 107 'k' */
    {0x00,0x41,0x7F,0x40,0x00}, /* 108 'l' */
    {0x7C,0x04,0x18,0x04,0x78}, /* 109 'm' */
    {0x7C,0x08,0x04,0x04,0x78}, /* 110 'n' */
    {0x38,0x44,0x44,0x44,0x38}, /* 111 'o' */
    {0x7C,0x14,0x14,0x14,0x08}, /* 112 'p' */
    {0x08,0x14,0x14,0x18,0x7C}, /* 113 'q' */
    {0x7C,0x08,0x04,0x04,0x08}, /* 114 'r' */
    {0x48,0x54,0x54,0x54,0x20}, /* 115 's' */
    {0x04,0x3F,0x44,0x40,0x20}, /* 116 't' */
    {0x3C,0x40,0x40,0x20,0x7C}, /* 117 'u' */
    {0x1C,0x20,0x40,0x20,0x1C}, /* 118 'v' */
    {0x3C,0x40,0x30,0x40,0x3C}, /* 119 'w' */
    {0x44,0x28,0x10,0x28,0x44}, /* 120 'x' */
    {0x0C,0x50,0x50,0x50,0x3C}, /* 121 'y' */
    {0x44,0x64,0x54,0x4C,0x44}, /* 122 'z' */
    {0x00,0x08,0x36,0x41,0x00}, /* 123 '{' */
    {0x00,0x00,0x7F,0x00,0x00}, /* 124 '|' */
    {0x00,0x41,0x36,0x08,0x00}, /* 125 '}' */
    {0x08,0x04,0x08,0x10,0x08}, /* 126 '~' */
};

int ep_gfx_text_w(const char *s, int scale)
{
    if (!s || !*s) return 0;
    if (scale < 1) scale = 1;
    int len = (int)strlen(s);
    return len * 6 * scale - scale;
}

void ep_gfx_text(ep_gfx_t *g, int x, int y, const char *s, uint32_t hex, int scale)
{
    if (!s || scale < 1) return;
    int cx = x;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char ch = *p;
        if (ch < 32 || ch > 126) ch = '?';
        const uint8_t *col = FONT5X7[ch - 32];
        for (int c = 0; c < 5; c++) {
            uint8_t bits = col[c];
            for (int r = 0; r < 7; r++) {
                if (bits & (1u << r)) {
                    if (scale == 1) {
                        ep_gfx_pixel(g, cx + c, y + r, hex);
                    } else {
                        ep_gfx_fill_rect(g, cx + c * scale, y + r * scale, scale, scale, hex);
                    }
                }
            }
        }
        cx += 6 * scale;
    }
}

void ep_gfx_text_center(ep_gfx_t *g, int cx, int y, const char *s, uint32_t hex, int scale)
{
    int w = ep_gfx_text_w(s, scale);
    ep_gfx_text(g, cx - w / 2, y, s, hex, scale);
}

void ep_gfx_text_right(ep_gfx_t *g, int rx, int y, const char *s, uint32_t hex, int scale)
{
    int w = ep_gfx_text_w(s, scale);
    ep_gfx_text(g, rx - w, y, s, hex, scale);
}

/* =========================================================================
 * Official OS/SDK Display Primitives (declared in firmware/sdk/esp_pedal_sdk.h)
 * ========================================================================= */

void ep_sdk_draw_status_strip(struct ep_gfx *gfx, const ep_ui_status_t *st)
{
    if (!gfx || !st) return;

    ep_gfx_fill_rect(gfx, 0, 0, EP_LCD_W, EP_LCD_STATUS_H, 0x0B0C10u);
    ep_gfx_hline(gfx, 0, EP_LCD_STATUS_H - 1, EP_LCD_W, 0x262A34u);

    /* Left: App index + name (scale 2 = 14 px = 1.84 mm physical height) */
    char left[48];
    snprintf(left, sizeof(left), "%u/%u %s",
             (unsigned)(st->app_index + 1),
             (unsigned)(st->app_count ? st->app_count : 6),
             st->app_name ? st->app_name : "FX");
    ep_gfx_text(gfx, 6, 5, left, 0xECEEF2u, 2);

    /* Right: mini tuner readout */
    if (st->tuner_note && st->tuner_note[0]) {
        char tbuf[24];
        int cents = (int)roundf(st->tuner_cents);
        snprintf(tbuf, sizeof(tbuf), "%s %+dc", st->tuner_note, cents);
        uint32_t tcol = (abs(cents) <= 5) ? 0x4CE88Au : 0xF2B84Bu;
        ep_gfx_text_right(gfx, 470, 5, tbuf, tcol, 2);
    }

    /* LED mode pill */
    uint32_t led_bg = st->led_tuner ? 0x1A2E3Au : 0x1B291Eu;
    uint32_t led_fg = st->led_tuner ? 0x62D8FFu : 0x7AE88Cu;
    ep_gfx_round_rect(gfx, 480, 2, 70, 20, 4, led_bg, led_fg, 1);
    ep_gfx_text_center(gfx, 515, 5, st->led_tuner ? "TUN" : "LVL", led_fg, 2);

    /* Right: FX ON / BYPASS pill */
    uint32_t fx_bg = st->bypassed ? 0x351B1Bu : 0x153620u;
    uint32_t fx_fg = st->bypassed ? 0xFF6B6Bu : 0x58F287u;
    ep_gfx_round_rect(gfx, 556, 2, 80, 20, 4, fx_bg, fx_fg, 1);
    ep_gfx_text_center(gfx, 596, 5, st->bypassed ? "BYPASS" : "FX ON", fx_fg, 2);
}

void ep_sdk_draw_pot_bar(struct ep_gfx *gfx, const ep_ui_pot_bar_t *bar)
{
    if (!gfx || !bar) return;

    int y0 = EP_LCD_H - EP_LCD_POTBAR_H; /* 130 */
    uint32_t accent = bar->accent_rgb ? bar->accent_rgb : 0xF05A28u;

    /* Bar background */
    ep_gfx_grad_v(gfx, 0, y0, EP_LCD_W, EP_LCD_POTBAR_H, 0x151820u, 0x0A0C10u);
    ep_gfx_hline(gfx, 0, y0, EP_LCD_W, ep_rgb_mix(0x282D38u, accent, 0.42f));

    for (int i = 0; i < EP_NUM_POTS; i++) {
        ep_rect_t col = ep_ui_pot_bar_column(i);

        if (i > 0) {
            ep_gfx_vline(gfx, col.x, y0 + 3, EP_LCD_POTBAR_H - 6, 0x262C38u);
        }

        const char *lbl = bar->slot[i].label ? bar->slot[i].label : "POT";
        const char *val = bar->slot[i].value ? bar->slot[i].value : "--";
        float norm = clampf(bar->slot[i].norm, 0.0f, 1.0f);

        /* Row 1: dynamic pot label (left) + live formatted value (right)
         * Scale 2 = 14 px tall = 1.84 mm on the 3.49" physical screen (super readable!) */
        ep_gfx_text(gfx, col.x + 8, y0 + 4, lbl, 0xC4CCD8u, 2);
        ep_gfx_text_right(gfx, col.x + col.w - 8, y0 + 4, val, 0xFFFFFFu, 2);

        /* Row 2: bold horizontal progress bar, centered directly over knob 1/2/3 */
        int bx = col.x + 8;
        int bw = col.w - 16;
        int by = y0 + 23;
        int bh = 13;
        ep_gfx_round_rect(gfx, bx, by, bw, bh, 4, 0x1F2430u, 0x333B4Du, 1);
        int fw = (int)roundf((float)(bw - 4) * norm);
        if (fw > 0) {
            ep_gfx_round_rect(gfx, bx + 2, by + 2, fw, bh - 4, 2, accent, accent, 0);
        }
        int tx = bx + 2 + fw;
        ep_gfx_vline(gfx, tx, by - 2, bh + 4, ep_rgb_mix(accent, 0xFFFFFFu, 0.50f));
    }
}
