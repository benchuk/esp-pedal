/**
 * @file ep_lcd_apps.h
 * @brief Native 640x172 panoramic C11 LCD renderer for esp-pedal:
 *        OS status strip with live Multi-FX chain bar + OS/SDK bottom pot bar +
 *        6 completely distinct audio-reactive effect app viewports +
 *        interactive 6-slot Chain Rack editor.
 * License: MIT
 */
#ifndef EP_LCD_APPS_H
#define EP_LCD_APPS_H

#include "ep_gfx.h"
#include "ep_sim_api.h"

#define EP_LCD_SPEC_BANDS 32

typedef struct {
    float state[EP_SIM_STATE_FLOATS];
    float scope_in[EP_SIM_SCOPE_LEN];
    float scope_out[EP_SIM_SCOPE_LEN];
    float spec_db[EP_LCD_SPEC_BANDS];
    char  tuner_note[16];
    char  pot_val[EP_NUM_POTS][24];
    float time_sec;
    float smooth_level;
    ep_chain_state_t chain;
    float fx_pots[EP_SIM_NUM_EFFECTS][3];
    bool  chain_editor;     /**< show the Chain Rack editor in the 640x106 viewport */
    int   chain_page;       /**< visible page of the 6-slot chain strip/rack (0..2), -1 = follow focus */
    bool  picker_open;      /**< show the all-effects quick-jump grid in the viewport */
    bool  solo;             /**< SOLO audition active (top-bar SOLO button highlighted) */
} ep_lcd_frame_t;

void ep_lcd_capture_frame(ep_sim_t *sim, ep_lcd_frame_t *frame, float time_sec);
void ep_lcd_render(ep_gfx_t *lcd, const ep_lcd_frame_t *frame);

/* Touch hit-testing in LCD coordinates (0..639, 0..171). */
typedef enum {
    EP_LCD_HIT_NONE = 0,
    EP_LCD_HIT_PILL,        /**< top-strip mini chain pill: index = position -> focus */
    EP_LCD_HIT_CHAIN_BTN,   /**< top-strip CHAIN button -> toggle editor */
    EP_LCD_HIT_SLOT_TOGGLE, /**< editor card body: index = position -> ON/OFF */
    EP_LCD_HIT_SLOT_LEFT,   /**< editor card ◀ : index = position -> move left */
    EP_LCD_HIT_SLOT_RIGHT,  /**< editor card ▶ : index = position -> move right */
    EP_LCD_HIT_SLOT_EDIT,   /**< editor card EDIT: index = position -> focus + open effect screen */
    EP_LCD_HIT_SLOT_SELECT, /**< editor card body (not the ON/OFF badge): index = position -> focus */
    EP_LCD_HIT_PAGE_PREV,   /**< [<] page button (top strip or Chain Rack) */
    EP_LCD_HIT_PAGE_NEXT,   /**< [>] page button (top strip or Chain Rack) */
    EP_LCD_HIT_PAGE_TAB,    /**< Chain Rack footer page tab: index = page -> show that page */
    EP_LCD_HIT_NAME,        /**< top-strip focused effect name -> open/close the effect picker */
    EP_LCD_HIT_PICK_FX,     /**< effect picker tile: index = effect index -> select it */
    EP_LCD_HIT_SEL_TOGGLE,  /**< top-strip [ON]/[OFF] pill of the selected effect -> toggle it in the chain */
    EP_LCD_HIT_MASTER,      /**< top-strip master [FX ON]/[BYPASS] pill -> toggle true bypass */
    EP_LCD_HIT_SOLO         /**< top-strip SOLO button -> toggle solo audition of the selected effect */
} ep_lcd_hit_kind_t;

ep_lcd_hit_kind_t ep_lcd_hit_test(const ep_lcd_frame_t *frame, int x, int y, int *index);

#endif /* EP_LCD_APPS_H */
