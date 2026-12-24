/**
 * @file wav_loader.h
 * @brief Dynamic WAV directory scanner & loader for the native esp-pedal simulator.
 * License: MIT
 */
#ifndef WAV_LOADER_H
#define WAV_LOADER_H

#include "ep_sim_api.h"
#include <stdbool.h>

#define EP_MAX_SAMPLES 64
#define EP_PATH_MAX    512

typedef struct {
    char paths[EP_MAX_SAMPLES][EP_PATH_MAX];
    char names[EP_MAX_SAMPLES][128];
    int  count;
    int  current;
} ep_sample_bank_t;

void ep_samples_init(ep_sample_bank_t *bank);
int  ep_samples_scan_dir(ep_sample_bank_t *bank, const char *dir_path);
bool ep_samples_load_index(ep_sample_bank_t *bank, ep_sim_t *sim, int idx);
bool ep_samples_load_file(ep_sample_bank_t *bank, ep_sim_t *sim, const char *path);
void ep_samples_load_fallback_pluck(ep_sim_t *sim);
const char *ep_samples_current_name(const ep_sample_bank_t *bank);

#endif /* WAV_LOADER_H */
