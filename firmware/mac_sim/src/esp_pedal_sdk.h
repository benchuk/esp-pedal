/**
 * @file esp_pedal_sdk.h
 * @brief esp-pedal Effect SDK - portable, zero-dependency, real-time-safe C11 API
 *        for effect "apps" running on the esp-pedal (ESP32-S3 + ES8388, 48 kHz).
 *
 * The same header is used by:
 *   - the on-device firmware (ESP-IDF), both for statically linked effects and for
 *     dynamically loaded native .elf effect plugins (Espressif esp_elf_loader), and
 *   - the desktop simulator (macOS / Linux), which loads the same effect sources.
 *
 * Real-time rules for effect code (process_block / on_footswitch / update_leds):
 *   - no malloc/free except through ep_host_t::alloc_* during init()
 *   - no blocking, no file I/O, no locks, no printf
 *   - bounded work per block (64 samples = 1.333 ms budget at 48 kHz)
 *
 * License: MIT (open source, like the rest of esp-pedal).
 */
#ifndef ESP_PEDAL_SDK_H
#define ESP_PEDAL_SDK_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ version */
#define EP_SDK_VERSION_MAJOR 1
#define EP_SDK_VERSION_MINOR 2
#define EP_SDK_VERSION ((EP_SDK_VERSION_MAJOR << 16) | EP_SDK_VERSION_MINOR)

/** Magic placed in ep_effect_t::magic so the loader can reject wrong/corrupt files. */
#define EP_EFFECT_MAGIC 0x45504658u /* "EPFX" */

/** pi as a float/double constant (M_PI is not part of standard C11). */
#define EP_PI 3.14159265358979323846

/* ------------------------------------------------------------- audio config */
#define EP_SAMPLE_RATE      48000u
#define EP_BLOCK_SMALL      32u    /* 0.667 ms */
#define EP_BLOCK_DEFAULT    64u    /* 1.333 ms - default I2S DMA block           */
#define EP_BLOCK_MAX        64u
/** Mono float full scale: +-1.0f == ES8388 0 dBFS (1.0 Vrms = 2.83 Vpp at the codec). */

#define EP_NUM_POTS 3
#define EP_NUM_LEDS 8
/** Front-panel LED bar segments on the panoramic hardware (24 x SK6812MINI-E). */
#define EP_LED_BAR_SEGMENTS 24

/* --------------------------------------------------------------- data types */
typedef struct { uint8_t r, g, b; } ep_led_rgb_t;

/** Digital side footswitches. The center FS_BYPASS switch and its latching
 *  true-bypass relay (HFD4/5-LSR) are owned by the OS and never reach apps. */
typedef enum {
    EP_FS_LEFT  = 0,
    EP_FS_RIGHT = 1,
} ep_fs_id_t;

typedef enum {
    EP_FS_SHORT_PRESS = 0, /**< pressed and released quickly (< ~400 ms)          */
    EP_FS_LONG_PRESS  = 1, /**< held >= ~600 ms, sent once when threshold reached  */
    EP_FS_DOUBLE_TAP  = 2, /**< two short presses within ~300 ms                   */
    EP_FS_HOLD_START  = 3, /**< held >= ~600 ms (momentary actions, e.g. freeze)  */
    EP_FS_HOLD_END    = 4, /**< released after a hold                              */
} ep_fs_event_t;

typedef enum {
    EP_ALLOC_INTERNAL = 0, /**< fast internal SRAM (biquad/filter states, small)  */
    EP_ALLOC_PSRAM    = 1, /**< 8 MB octal PSRAM (long delay lines, loopers)      */
} ep_mem_kind_t;

typedef enum {
    EP_PARAM_TOGGLE = 0,   /**< 0/1                                                */
    EP_PARAM_ENUM   = 1,   /**< 0 .. count-1, labels in enum_labels                */
    EP_PARAM_RANGE  = 2,   /**< integer min..max (e.g. 0..100 %)                   */
} ep_param_type_t;

#define EP_MAX_PARAMS 8
typedef struct {
    const char      *name;        /**< shown on the touchscreen, e.g. "Bright"    */
    ep_param_type_t  type;
    int32_t          min, max, def;
    const char *const *enum_labels; /**< for EP_PARAM_ENUM, else NULL             */
    uint8_t          enum_count;
} ep_param_desc_t;

/** How the UI should format a pot value (effect may override with format_pot()). */
typedef enum {
    EP_POT_FMT_PERCENT = 0, /**< 0..100 %                                          */
    EP_POT_FMT_DB,          /**< level in dB                                       */
    EP_POT_FMT_HZ,          /**< frequency                                         */
    EP_POT_FMT_MS,          /**< time                                              */
    EP_POT_FMT_CUSTOM,      /**< use format_pot()                                  */
} ep_pot_fmt_t;

/** Snapshot of the controls handed to process_block() once per block. */
typedef struct {
    float    pot[EP_NUM_POTS];  /**< smoothed, normalized 0.0f .. 1.0f            */
    uint32_t block_index;       /**< increments every block                        */
    bool     bypassed;          /**< true while the relay is in true bypass        */
} ep_controls_t;

/** Services the host (OS or simulator) offers to the effect. */
typedef struct {
    uint32_t sdk_version;
    uint32_t sample_rate;   /**< always EP_SAMPLE_RATE for v1                     */
    uint32_t block_size;    /**< 32 or 64                                         */
    /** Zero-initialised allocation. kind selects internal SRAM or PSRAM.
     *  Only call from init(). Returns NULL on failure. */
    void *(*alloc)(size_t bytes, ep_mem_kind_t kind);
    void  (*release)(void *ptr);
    /** Optional host log (may be NULL). Never call from process_block(). */
    void  (*log)(const char *msg);
} ep_host_t;

static inline void *ep_alloc_psram(const ep_host_t *h, size_t n)    { return h->alloc(n, EP_ALLOC_PSRAM); }
static inline void *ep_alloc_internal(const ep_host_t *h, size_t n) { return h->alloc(n, EP_ALLOC_INTERNAL); }

/** Status/telemetry for the touchscreen and LEDs (all optional fields). */
typedef struct {
    char  text[48];      /**< one-line status, e.g. "Boost ON | Bright OFF"      */
    char  note[8];       /**< tuner: note name, e.g. "A2"                         */
    float cents;         /**< tuner: -50 .. +50                                   */
    float frequency_hz;  /**< tuner: detected fundamental, 0 if none              */
    float bpm;           /**< delay/looper: tempo, 0 if n/a                       */
    float level_db;      /**< meter                                               */
} ep_status_t;

/* ------------------------------------------------------- effect descriptor */
/**
 * Every effect exports exactly one const instance named "ep_effect_descriptor"
 * (EP_EFFECT_EXPORT_SYMBOL). The loader finds it by name in the .elf symbol
 * table; statically linked effects are referenced directly.
 */
#define EP_EFFECT_EXPORT_SYMBOL "ep_effect_descriptor"

typedef struct ep_effect {
    uint32_t    magic;        /**< EP_EFFECT_MAGIC                                */
    uint32_t    sdk_version;  /**< EP_SDK_VERSION the effect was built against    */
    const char *id;           /**< unique reverse-dns-ish id, e.g. "org.2bit.overdrive" */
    const char *name;         /**< "Overdrive"                                    */
    const char *author;
    const char *version;      /**< "1.0.0"                                        */
    const char *category;     /**< "Drive", "Delay", "Tuner", ...                 */
    const char *pot_names[EP_NUM_POTS];
    ep_pot_fmt_t pot_fmt[EP_NUM_POTS];
    const char *fs_left_label;   /**< default LED/screen label for FS_LEFT        */
    const char *fs_right_label;  /**< default LED/screen label for FS_RIGHT       */
    const ep_param_desc_t *params;
    uint8_t     param_count;

    /** Create instance state. Return NULL on failure. */
    void *(*init)(const ep_host_t *host);
    void  (*deinit)(void *state);
    /** Process n (BLOCK_SMALL or BLOCK_DEFAULT) mono float samples in -> out.
     *  in and out may alias. */
    void  (*process_block)(void *state, const float *in, float *out, uint32_t n,
                           const ep_controls_t *ctl);
    /** Side footswitch event (called between blocks on the audio core). */
    void  (*on_footswitch)(void *state, ep_fs_id_t fs, ep_fs_event_t ev);
    /** Fill the 8 RGB LEDs; called by the host at 30..60 Hz. */
    void  (*update_leds)(void *state, ep_led_rgb_t leds[EP_NUM_LEDS]);

    /* ---- optional (may be NULL) ---- */
    void  (*get_status_text)(void *state, ep_status_t *out);
    void  (*format_pot)(void *state, int pot, float value, char *buf, size_t len);
    int32_t (*get_param)(void *state, int idx);
    void  (*set_param)(void *state, int idx, int32_t value);
} ep_effect_t;


/* ====================================================================
 * LCD UI architecture (SDK 1.2) - panoramic 3.49" 640x172 bar LCD front panel
 * ====================================================================
 * Physical front panel (top -> bottom), matching the real hardware:
 *
 *   [ 24-segment slim RGB LED bar: 24x SK6812MINI-E / WS2812B-2020, 3.5 mm pitch ] [LED MODE]
 *        84.0 mm == active LCD width, 11 px-equiv. above LCD bezel   BTN_LED_MODE: LVL / TUN
 *   +--------------------------------------------------------------+
 *   | OS status strip (thin, optional)                             |
 *   |--------------------------------------------------------------|
 *   |                                                              |
 *   | APP VIEWPORT - 100 % drawn by the active effect app          |
 *   | (every app may use its own layout, palette, typography)      |
 *   |                                                              |
 *   |--------------------------------------------------------------|
 *   | OS/SDK POT BAR: [ POT 1 ] [ POT 2 ] [ POT 3 ]   3 columns    |
 *   +--------------------------------------------------------------+
 *        ( KNOB 1 )      ( KNOB 2 )      ( KNOB 3 )   <- directly below,
 *            1               2               3          aligned 1-to-1
 *
 * The chassis carries NO dynamic text: pot labels/values change per app,
 * so they are only ever drawn on the LCD (bottom pot bar). The enclosure
 * only has static silkscreen ("1 2 3", "LED MODE", "LVL / TUN", ...).
 *
 * Screen ownership:
 *   - The OS owns the top status strip and the bottom potentiometer bar.
 *     Apps never draw there; they only provide pot labels (pot_names[] /
 *     format_pot()) and may pick an accent colour for the bar.
 *   - The app owns the whole viewport between them (ep_ui_viewport()).
 *   - BTN_LED_MODE (the LED MODE button) and the 24-LED bar are owned by
 *     the OS: the bar shows LEVEL (post-FX output, 24-segment VU with
 *     peak hold) or TUNER (pre-FX dry input, 24-segment center-lock).
 *     Apps do not need update_leds() for these two OS modes.
 *
 * Display: 3.49" panoramic Bar IPS capacitive touch, AXS15231B, QSPI + I2C.
 *   Active area 84.0 x 22.6 mm = 640 x 172 px.
 *   y   0..23   OS status strip            (EP_LCD_STATUS_H = 24)
 *   y  24..129  APP VIEWPORT 640 x 106
 *   y 130..171  OS/SDK pot bar, 3 x 213 px (EP_LCD_POTBAR_H = 42)
 */
#define EP_SDK_UI_VERSION 1

/** Logical LCD resolution (landscape). Simulator/devices may scale it. */
#define EP_LCD_W 640
#define EP_LCD_H 172
/** Optional thin OS status strip at the top of the LCD. */
#define EP_LCD_STATUS_H 24
/** Standardized OS/SDK bottom potentiometer bar height. */
#define EP_LCD_POTBAR_H 42

typedef struct { int16_t x, y, w, h; } ep_rect_t;

/** Which strips the OS shows. Defaults: status on, pot bar on. */
typedef struct {
    bool show_status_strip;
    bool show_pot_bar;
} ep_ui_layout_t;

/** Rectangle of the app viewport for a given layout (app-owned area). */
static inline ep_rect_t ep_ui_viewport(const ep_ui_layout_t *l)
{
    ep_rect_t r;
    int16_t top = (l && !l->show_status_strip) ? 0 : EP_LCD_STATUS_H;
    int16_t bot = (l && !l->show_pot_bar) ? 0 : EP_LCD_POTBAR_H;
    r.x = 0; r.y = top; r.w = EP_LCD_W; r.h = (int16_t)(EP_LCD_H - top - bot);
    return r;
}

/** Rectangle of column `pot` (0..2) inside the bottom potentiometer bar.
 *  Column centres line up with the centres of the 3 physical knobs. */
static inline ep_rect_t ep_ui_pot_bar_column(int pot)
{
    ep_rect_t r;
    int16_t cw = EP_LCD_W / EP_NUM_POTS;
    if (pot < 0) pot = 0;
    if (pot >= EP_NUM_POTS) pot = EP_NUM_POTS - 1;
    r.x = (int16_t)(pot * cw); r.y = EP_LCD_H - EP_LCD_POTBAR_H;
    r.w = (pot == EP_NUM_POTS - 1) ? (int16_t)(EP_LCD_W - r.x) : cw;
    r.h = EP_LCD_POTBAR_H;
    return r;
}

/** Style of the progress indicator drawn for each pot in the bar. */
typedef enum {
    EP_POT_BAR_LINEAR = 0, /**< horizontal progress bar (default)  */
    EP_POT_BAR_ARC    = 1, /**< 270-degree arc like the knob        */
} ep_pot_bar_style_t;

/** One column of the OS/SDK bottom potentiometer bar. */
typedef struct {
    const char *label;   /**< programmable label from the app, e.g. "Drive"   */
    const char *value;   /**< formatted live value, e.g. "62 %" or "-4.5 dB"  */
    float       norm;    /**< knob position 0..1 for the progress indicator   */
} ep_ui_pot_slot_t;

/** Standardized OS/SDK bottom potentiometer bar (drawn by the OS). */
typedef struct {
    ep_ui_pot_slot_t    slot[EP_NUM_POTS];
    ep_pot_bar_style_t  style;
    uint32_t            accent_rgb; /**< 0xRRGGBB; 0 = OS default accent       */
} ep_ui_pot_bar_t;

/** Content of the optional top OS status strip (drawn by the OS). */
typedef struct {
    const char *app_name;    /**< active effect app name                      */
    uint8_t     app_index;   /**< 0-based index of the app                    */
    uint8_t     app_count;
    bool        bypassed;    /**< true-bypass relay state                     */
    bool        led_tuner;   /**< LED strip mode: false = LEVEL, true = TUNER */
    const char *tuner_note;  /**< mini tuner readout, e.g. "A2" (or "")       */
    float       tuner_cents;
} ep_ui_status_t;

/* Drawing hooks: implemented by the OS display driver on the device and
 * mirrored by the simulator's LCD renderer (mac_sim/web/lcd_screens.js uses
 * exactly these rectangles, scaled by 3). Declared only, so the header stays
 * portable and declaration-only. */
struct ep_gfx; /**< opaque display/canvas context provided by the OS */
void ep_sdk_draw_status_strip(struct ep_gfx *gfx, const ep_ui_status_t *st);
void ep_sdk_draw_pot_bar(struct ep_gfx *gfx, const ep_ui_pot_bar_t *bar);

/** Convenience: helper to scale a 0..1 pot exponentially between lo and hi. */
/* (implemented in each effect as needed; header stays declaration-only) */

#ifdef __cplusplus
}
#endif
#endif /* ESP_PEDAL_SDK_H */
