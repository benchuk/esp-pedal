/**
 * @file wav_loader.c
 * @brief Dynamic WAV directory scanner & file loader for esp-pedal native simulator.
 * License: MIT
 */
#include "wav_loader.h"

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool ends_with_wav(const char *s)
{
    size_t n = strlen(s);
    if (n < 4) return false;
    return tolower((unsigned char)s[n - 4]) == '.' &&
           tolower((unsigned char)s[n - 3]) == 'w' &&
           tolower((unsigned char)s[n - 2]) == 'a' &&
           tolower((unsigned char)s[n - 1]) == 'v';
}

static void copy_str(char *dst, size_t dst_sz, const char *src)
{
    if (!dst || dst_sz == 0) return;
    size_t n = strlen(src);
    if (n >= dst_sz) n = dst_sz - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static const char *basename_ptr(const char *path)
{
    const char *p = strrchr(path, '/');
    return p ? p + 1 : path;
}

static int cmp_str_idx(const void *a, const void *b)
{
    const char *sa = (const char *)a;
    const char *sb = (const char *)b;
    return strcmp(sa, sb);
}

void ep_samples_init(ep_sample_bank_t *bank)
{
    memset(bank, 0, sizeof(*bank));
    bank->current = -1;
}

int ep_samples_scan_dir(ep_sample_bank_t *bank, const char *dir_path)
{
    DIR *d = opendir(dir_path);
    if (!d) return 0;

    char tmp[EP_MAX_SAMPLES][EP_PATH_MAX];
    int n = 0;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && n < EP_MAX_SAMPLES) {
        if (ent->d_name[0] == '.') continue;
        if (!ends_with_wav(ent->d_name)) continue;
        int written = snprintf(tmp[n], EP_PATH_MAX, "%s/%s", dir_path, ent->d_name);
        if (written > 0 && written < EP_PATH_MAX) {
            n++;
        }
    }
    closedir(d);

    if (n > 1) {
        qsort(tmp, (size_t)n, EP_PATH_MAX, cmp_str_idx);
    }

    for (int i = 0; i < n && bank->count < EP_MAX_SAMPLES; i++) {
        /* Skip files already in the bank (same basename from another folder), so
         * several candidate folders can be merged without duplicates. */
        const char *bn = basename_ptr(tmp[i]);
        bool dup = false;
        for (int j = 0; j < bank->count; j++) {
            if (strcmp(bank->names[j], bn) == 0) { dup = true; break; }
        }
        if (dup) continue;
        copy_str(bank->paths[bank->count], EP_PATH_MAX, tmp[i]);
        copy_str(bank->names[bank->count], sizeof(bank->names[0]), basename_ptr(tmp[i]));
        bank->count++;
    }
    return n;
}

static bool load_wav_from_disk(ep_sim_t *sim, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    long sz = ftell(f);
    if (sz <= 44 || sz > 64 * 1024 * 1024L) { fclose(f); return false; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return false; }

    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return false; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);

    int rc = -1;
    if ((long)rd == sz) {
        rc = ep_sim_load_wav(sim, buf, (int)sz);
    }
    free(buf);
    return rc == 0;
}

bool ep_samples_load_index(ep_sample_bank_t *bank, ep_sim_t *sim, int idx)
{
    if (bank->count <= 0) return false;
    while (idx < 0) idx += bank->count;
    idx %= bank->count;
    if (load_wav_from_disk(sim, bank->paths[idx])) {
        bank->current = idx;
        return true;
    }
    return false;
}

bool ep_samples_load_file(ep_sample_bank_t *bank, ep_sim_t *sim, const char *path)
{
    if (!path || !path[0]) return false;
    if (!load_wav_from_disk(sim, path)) return false;

    for (int i = 0; i < bank->count; i++) {
        if (strcmp(bank->paths[i], path) == 0) {
            bank->current = i;
            return true;
        }
    }
    if (bank->count < EP_MAX_SAMPLES) {
        int idx = bank->count++;
        copy_str(bank->paths[idx], EP_PATH_MAX, path);
        copy_str(bank->names[idx], sizeof(bank->names[0]), basename_ptr(path));
        bank->current = idx;
    } else {
        int idx = EP_MAX_SAMPLES - 1;
        copy_str(bank->paths[idx], EP_PATH_MAX, path);
        copy_str(bank->names[idx], sizeof(bank->names[0]), basename_ptr(path));
        bank->current = idx;
    }
    return true;
}

void ep_samples_load_fallback_pluck(ep_sim_t *sim)
{
    const int sr = 48000;
    const int n = sr * 2;
    float *buf = (float *)calloc((size_t)n, sizeof(float));
    if (!buf) return;
    /* Simple A2 (110 Hz) + E3 (164.81 Hz) electric guitar fallback */
    for (int i = 0; i < n; i++) {
        double t = (double)i / (double)sr;
        double env = exp(-t * 2.2) * (1.0 - exp(-t * 350.0));
        double s = 0.45 * sin(2.0 * 3.14159265358979323846 * 110.0 * t)
                 + 0.25 * sin(2.0 * 3.14159265358979323846 * 220.0 * t)
                 + 0.14 * sin(2.0 * 3.14159265358979323846 * 330.0 * t)
                 + 0.16 * sin(2.0 * 3.14159265358979323846 * 164.81 * t);
        buf[i] = (float)(s * env * 0.65);
    }
    ep_sim_load_samples(sim, buf, n, sr);
    free(buf);
}

const char *ep_samples_current_name(const ep_sample_bank_t *bank)
{
    if (bank->current >= 0 && bank->current < bank->count) {
        return bank->names[bank->current];
    }
    return "Built-in Test Pluck";
}
