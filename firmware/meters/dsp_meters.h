/**
 * @file dsp_meters.h
 * @brief Always-on background meters for esp-pedal: pre-FX TUNER + post-FX LEVEL.
 *
 *  dry guitar in --+----------------------> [active effect] --+--> wet out --> DAC
 *                  |                                          |
 *                  +--> TUNER (YIN, pre-FX, always running)   +--> LEVEL (RMS/peak, post-FX)
 *                                                              |
 *              BTN_LED_MODE (SW3) selects which meter drives the 8 RGB LEDs
 *
 * Both meters run continuously, whatever effect is active and even in true bypass.
 * License: MIT
 */
#ifndef EP_DSP_METERS_H
#define EP_DSP_METERS_H

#include <stdint.h>
#include <stdbool.h>
#include "../sdk/esp_pedal_sdk.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { EP_LED_MODE_LEVEL = 0, EP_LED_MODE_TUNER = 1 } ep_led_mode_t;

typedef struct {
    /* tuner (pre-FX dry input) */
    float tuner_hz;        /**< detected fundamental, 0 if none */
    float tuner_cents;     /**< -50 .. +50 */
    int   tuner_midi;      /**< MIDI note number, -1 if none */
    char  tuner_note[8];   /**< e.g. "E2" */
    float tuner_conf;      /**< 0..1 */
    bool  tuner_valid;
    float a4;
    /* level (post-FX output) */
    float rms_db;          /**< RMS dBFS, ballistics applied */
    float peak_db;         /**< peak dBFS, ballistics applied */
    float peak_hold_db;    /**< peak hold, slow decay */
    bool  clip;            /**< peak >= -0.5 dBFS within hold time */
    /* LED bar */
    ep_led_mode_t led_mode;
    ep_led_rgb_t  leds[EP_NUM_LEDS];
} ep_meters_state_t;

typedef struct ep_meters ep_meters_t;

/** Allocate meters (uses malloc once). Returns NULL on failure. */
ep_meters_t *ep_meters_create(void);
void ep_meters_destroy(ep_meters_t *m);
void ep_meters_reset(ep_meters_t *m);

/** Feed n samples of the DRY input (pre-effect). */
void ep_meters_feed_input(ep_meters_t *m, const float *dry, uint32_t n);
/** Feed n samples of the final OUTPUT (post-effect, after everything). */
void ep_meters_feed_output(ep_meters_t *m, const float *wet, uint32_t n);

void ep_meters_set_led_mode(ep_meters_t *m, ep_led_mode_t mode);
void ep_meters_toggle_led_mode(ep_meters_t *m);
void ep_meters_set_a4(ep_meters_t *m, float a4);

/** Recompute LED colours from the selected meter and copy the state out. */
void ep_meters_get_state(ep_meters_t *m, ep_meters_state_t *out);

#ifdef __cplusplus
}
#endif
#endif /* EP_DSP_METERS_H */
