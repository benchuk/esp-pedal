/**
 * @file ep_sim_cli.c
 * @brief Command-line harness for the esp-pedal simulator library.
 *
 * usage: ep_sim_cli <in.wav> <out.wav> [effect 0..5] [pot1 pot2 pot3] [bypass 0/1]
 *        Prints the final tuner (pre-FX) and level (post-FX) readings.
 */
#include "ep_sim_api.h"
#include <stdio.h>
#include <stdlib.h>

static uint8_t *read_file(const char *path, int *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    *len = (int)n;
    return b;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <in.wav> <out.wav> [effect 0..5] [p1 p2 p3] [bypass]\n", argv[0]);
        for (int i = 0; i < EP_SIM_NUM_EFFECTS; i++) fprintf(stderr, "  %d %s\n", i, ep_sim_effect_name(i));
        return 1;
    }
    int len = 0;
    uint8_t *data = read_file(argv[1], &len);
    if (!data) { fprintf(stderr, "cannot read %s\n", argv[1]); return 2; }
    ep_sim_t *s = ep_sim_create();
    if (!s) { fprintf(stderr, "create failed\n"); return 3; }
    int rc = ep_sim_load_wav(s, data, len);
    free(data);
    if (rc) { fprintf(stderr, "WAV load error %d\n", rc); return 4; }
    if (argc > 3) ep_sim_set_effect(s, atoi(argv[3]));
    if (argc > 6) for (int p = 0; p < 3; p++) ep_sim_set_pot(s, p, (float)atof(argv[4 + p]));
    if (argc > 7) ep_sim_set_bypass(s, atoi(argv[7]));
    rc = ep_sim_render_wav(s, argv[2]);
    if (rc) { fprintf(stderr, "render error %d\n", rc); return 5; }
    float st[EP_SIM_STATE_FLOATS];
    ep_sim_get_state(s, st);
    char note[8], pots[3][32];
    ep_sim_tuner_note(s, note, sizeof note);
    for (int p = 0; p < 3; p++) ep_sim_format_pot(s, p, pots[p], sizeof pots[p]);
    printf("%s: %s | %s=%s %s=%s %s=%s | bypass=%d\n", ep_sim_version(),
           ep_sim_effect_name((int)st[0]),
           ep_sim_pot_name((int)st[0], 0), pots[0], ep_sim_pot_name((int)st[0], 1), pots[1],
           ep_sim_pot_name((int)st[0], 2), pots[2], (int)st[1]);
    printf("tuner(pre-FX): %s %.2f Hz %+.1f cents | level(post-FX): RMS %.1f dBFS peak %.1f dBFS | NaN count %d\n",
           note, st[6], st[7], st[10], st[11], (int)st[50]);
    ep_sim_destroy(s);
    return 0;
}
