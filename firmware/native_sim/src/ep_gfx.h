/**
 * @file ep_gfx.h
 * @brief Lightweight C11 software 2D graphics library for the esp-pedal
 *        640x172 panoramic LCD framebuffer and chassis chrome.
 *
 * Implements the OS/SDK display primitives declared in esp_pedal_sdk.h:
 *   - ep_sdk_draw_status_strip()
 *   - ep_sdk_draw_pot_bar()
 *
 * License: MIT
 */
#ifndef EP_GFX_H
#define EP_GFX_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_pedal_sdk.h"

struct ep_gfx {
    uint32_t *fb;
    int w;
    int h;
    int clip_x0;
    int clip_y0;
    int clip_x1;
    int clip_y1;
};

typedef struct ep_gfx ep_gfx_t;

void ep_gfx_init(ep_gfx_t *g, uint32_t *fb, int w, int h);
void ep_gfx_set_clip(ep_gfx_t *g, int x, int y, int w, int h);
void ep_gfx_reset_clip(ep_gfx_t *g);

uint32_t ep_rgb(uint32_t hex);
uint32_t ep_rgb_mix(uint32_t c0, uint32_t c1, float t);
uint32_t ep_rgb_scale(uint32_t hex, float s);

void ep_gfx_clear(ep_gfx_t *g, uint32_t hex);
void ep_gfx_pixel(ep_gfx_t *g, int x, int y, uint32_t hex);
void ep_gfx_pixel_a(ep_gfx_t *g, int x, int y, uint32_t hex, uint8_t alpha);

void ep_gfx_fill_rect(ep_gfx_t *g, int x, int y, int w, int h, uint32_t hex);
void ep_gfx_fill_rect_a(ep_gfx_t *g, int x, int y, int w, int h, uint32_t hex, uint8_t alpha);
void ep_gfx_stroke_rect(ep_gfx_t *g, int x, int y, int w, int h, uint32_t hex);
void ep_gfx_grad_v(ep_gfx_t *g, int x, int y, int w, int h, uint32_t top_hex, uint32_t bot_hex);

void ep_gfx_round_rect(ep_gfx_t *g, int x, int y, int w, int h, int r, uint32_t fill_hex, uint32_t border_hex, int border_px);
void ep_gfx_round_rect_a(ep_gfx_t *g, int x, int y, int w, int h, int r, uint32_t fill_hex, uint8_t alpha);

void ep_gfx_hline(ep_gfx_t *g, int x, int y, int len, uint32_t hex);
void ep_gfx_vline(ep_gfx_t *g, int x, int y, int len, uint32_t hex);
void ep_gfx_line(ep_gfx_t *g, float x0, float y0, float x1, float y1, uint32_t hex, uint8_t alpha);
void ep_gfx_thick_line(ep_gfx_t *g, float x0, float y0, float x1, float y1, float thickness, uint32_t hex, uint8_t alpha);

void ep_gfx_fill_circle(ep_gfx_t *g, float cx, float cy, float r, uint32_t hex, uint8_t alpha);
void ep_gfx_stroke_circle(ep_gfx_t *g, float cx, float cy, float r, float thickness, uint32_t hex, uint8_t alpha);
void ep_gfx_radial_glow(ep_gfx_t *g, float cx, float cy, float r, uint32_t hex, uint8_t max_alpha);
void ep_gfx_arc(ep_gfx_t *g, float cx, float cy, float r, float thickness, float a0_deg, float a1_deg, uint32_t hex, uint8_t alpha);

/* Crisp 5x7 bitmap font (ASCII 32..126) */
int  ep_gfx_text_w(const char *s, int scale);
void ep_gfx_text(ep_gfx_t *g, int x, int y, const char *s, uint32_t hex, int scale);
void ep_gfx_text_center(ep_gfx_t *g, int cx, int y, const char *s, uint32_t hex, int scale);
void ep_gfx_text_right(ep_gfx_t *g, int rx, int y, const char *s, uint32_t hex, int scale);

/* Blit another ARGB8888 buffer 1:1 into g */
void ep_gfx_blit(ep_gfx_t *g, int dx, int dy, const uint32_t *src, int sw, int sh);

#endif /* EP_GFX_H */
