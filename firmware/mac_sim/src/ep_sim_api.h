/**
 * @file ep_sim_api.h
 * @brief C ABI of the esp-pedal simulator DSP library (libesp_pedal.dylib / .so).
 *
 * Loaded by the Python browser-UI server through ctypes, and by the native CLI
 * test harness ep_sim_cli. All functions are thread-safe per handle (internal mutex).
 * License: MIT
 */
#ifndef EP_SIM_API_H
#define EP_SIM_API_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define EP_API
#else
#define EP_API __attribute__((visibility("default")))
#endif

#define EP_SIM_NUM_EFFECTS 17
#define EP_SIM_STATE_FLOATS 64
#define EP_SIM_SCOPE_LEN 256

typedef struct ep_sim ep_sim_t;

/** State layout returned by ep_sim_get_state() (float array, EP_SIM_STATE_FLOATS). */
enum {
    EP_ST_EFFECT = 0,        /**< active effect index 0..5 */
    EP_ST_BYPASS,            /**< 1 = true bypass */
    EP_ST_LED_MODE,          /**< 0 = LEVEL, 1 = TUNER */
    EP_ST_POT0, EP_ST_POT1, EP_ST_POT2,
    EP_ST_TUNER_HZ,          /**< pre-FX tuner */
    EP_ST_TUNER_CENTS,
    EP_ST_TUNER_MIDI,        /**< -1 if none */
    EP_ST_TUNER_VALID,
    EP_ST_RMS_DB,            /**< post-FX level */
    EP_ST_PEAK_DB,
    EP_ST_PEAK_HOLD_DB,
    EP_ST_CLIP,
    EP_ST_PLAYING,
    EP_ST_POSITION,          /**< playback position 0..1 */
    EP_ST_LENGTH_SEC,
    EP_ST_SAMPLE_RATE,
    EP_ST_LOOP,
    EP_ST_INPUT_GAIN_DB,
    EP_ST_LED_BASE = 24,     /**< 24..47: 8 LEDs x (r, g, b), 0..255 */
    EP_ST_SCOPE_IN = 48,     /**< unused here; scope via ep_sim_get_scope */
    EP_ST_CPU_LOAD = 49,     /**< processing time / real time, 0..n */
    EP_ST_NAN_COUNT = 50,    /**< NaN/Inf samples seen at the output since load */
    EP_ST_BLOCKS = 51
};

EP_API ep_sim_t *ep_sim_create(void);
EP_API void      ep_sim_destroy(ep_sim_t *s);

/** Load WAV bytes (16/24/32-bit PCM or 32-bit float, mono or multi-channel). 0 = ok. */
EP_API int   ep_sim_load_wav(ep_sim_t *s, const uint8_t *data, int len);
/** Load mono float samples (copied), resampled from src_rate to 48 kHz if needed. */
EP_API int   ep_sim_load_samples(ep_sim_t *s, const float *mono, int n, int src_rate);

EP_API void  ep_sim_set_effect(ep_sim_t *s, int index);
EP_API void  ep_sim_set_bypass(ep_sim_t *s, int bypass);
EP_API void  ep_sim_set_pot(ep_sim_t *s, int pot, float value);
EP_API void  ep_sim_set_led_mode(ep_sim_t *s, int mode);     /**< 0 LEVEL, 1 TUNER, <0 toggle */
EP_API void  ep_sim_set_playing(ep_sim_t *s, int playing);
EP_API void  ep_sim_set_loop(ep_sim_t *s, int loop);
EP_API void  ep_sim_seek(ep_sim_t *s, float position01);
EP_API void  ep_sim_set_input_gain_db(ep_sim_t *s, float db);
EP_API void  ep_sim_set_param(ep_sim_t *s, int effect, int param, int value);
EP_API int   ep_sim_get_param(ep_sim_t *s, int effect, int param);
EP_API void  ep_sim_footswitch(ep_sim_t *s, int fs, int event); /**< fs 0 left, 1 right */

/** Process the next n playback samples into out (silence when stopped). */
EP_API void  ep_sim_process_block(ep_sim_t *s, float *out, int n);
/** Process external input (live input mode) instead of the loaded file. */
EP_API void  ep_sim_process_input(ep_sim_t *s, const float *in, float *out, int n);

EP_API void  ep_sim_get_state(ep_sim_t *s, float *out64);
/** Copy scope traces: which 0 = dry input, 1 = wet output. Returns count copied. */
EP_API int   ep_sim_get_scope(ep_sim_t *s, int which, float *out, int n);
/** Spectrum of the wet output, n log-spaced bands 40 Hz..16 kHz, dB values. */
EP_API int   ep_sim_get_spectrum(ep_sim_t *s, float *out_db, int n);

/** Static strings (never freed). */
EP_API const char *ep_sim_effect_name(int index);
EP_API const char *ep_sim_pot_name(int effect, int pot);
EP_API void  ep_sim_format_pot(ep_sim_t *s, int pot, char *buf, int len);
EP_API void  ep_sim_tuner_note(ep_sim_t *s, char *buf, int len);
EP_API void  ep_sim_status_text(ep_sim_t *s, char *buf, int len);
EP_API const char *ep_sim_version(void);

/** Render the whole loaded file offline with the current settings; writes 16-bit WAV. 0 = ok. */
EP_API int   ep_sim_render_wav(ep_sim_t *s, const char *path);
/** Render to memory: returns frames written, or <0 on error. */
EP_API int   ep_sim_render(ep_sim_t *s, float *out, int max_frames);


/* ------------------------------------------------------------- Multi-FX Chain
 * Up to EP_CHAIN_MAX_SLOTS (= all 6 built-in effects) in series on the same
 * 64-sample block: no extra latency. Every effect keeps its own warm instance
 * and its own saved knob positions; slots are addressed by POSITION (0..5,
 * left-to-right signal flow). The engine starts in single-effect mode so the
 * legacy API behaves exactly as before; the native simulator enables chain mode. */
#define EP_CHAIN_MAX_SLOTS EP_SIM_NUM_EFFECTS

typedef struct {
    int   chain_mode;                       /**< 1 = series chain active */
    int   order[EP_CHAIN_MAX_SLOTS];        /**< effect index at each position */
    int   enabled[EP_CHAIN_MAX_SLOTS];      /**< 1 = effect at this position is ON */
    int   focus_pos;                        /**< position of the focused effect */
    int   focus_effect;                     /**< focused effect index (= active effect) */
    int   active_count;                     /**< number of enabled slots */
    float esp32_cpu_pct;                    /**< estimated ESP32-S3 Core 1 load, % */
    float latency_ms;                       /**< estimated hardware latency (4.0 ms) */
} ep_chain_state_t;

EP_API void  ep_sim_chain_set_mode(ep_sim_t *s, bool enabled);
EP_API bool  ep_sim_chain_is_mode(ep_sim_t *s);
/** SOLO audition: while on, only the focused (selected) effect is heard (forced audible even
 *  if it is OFF in the chain); all other effects pass dry. The stored ON/OFF states are not
 *  modified, so turning solo off restores the chain exactly. Solo follows the selection. */
EP_API void  ep_sim_chain_set_solo(ep_sim_t *s, bool on);
EP_API bool  ep_sim_chain_get_solo(ep_sim_t *s);
EP_API void  ep_sim_chain_toggle_slot(ep_sim_t *s, int pos);
EP_API void  ep_sim_chain_set_enabled(ep_sim_t *s, int pos, bool on);
EP_API bool  ep_sim_chain_slot_enabled(ep_sim_t *s, int pos);
/** Swap slot 'pos' with 'pos + delta' (-1 = left, +1 = right). Returns new position of the moved slot. */
EP_API int   ep_sim_chain_move_slot(ep_sim_t *s, int pos, int delta);
EP_API void  ep_sim_chain_focus_slot(ep_sim_t *s, int pos);
/** Move the focus 'delta' positions along the chain order (wraps). */
EP_API void  ep_sim_chain_focus_step(ep_sim_t *s, int delta);
EP_API void  ep_sim_chain_get_state(ep_sim_t *s, ep_chain_state_t *out);
/** Saved knob positions of any effect (independent per effect). */
EP_API float ep_sim_get_effect_pot(ep_sim_t *s, int effect, int pot);
EP_API const char *ep_sim_effect_short_name(int index);
EP_API float ep_sim_chain_effect_cpu_pct(int effect);

#ifdef __cplusplus
}
#endif
#endif /* EP_SIM_API_H */
