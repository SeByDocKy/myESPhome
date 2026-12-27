/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LTE cell search on one raw S31 capture (8 MS/s). Plain C, also built on the PC. */
#pragma once
#include <stdint.h>
#include "cell_search.h"

#define SCAN_DEC_MIN 8      /* sizes the 1 MS/s buffers */
#define SCAN_DEC_MAX 40     /* capture rates: SCAN_DEC_MIN .. SCAN_DEC_MAX MS/s, decimated to 1 MS/s */
#define SCAN_RAW_MAX 16380
#define SCAN_MAX_CELLS 24

struct scan_cell {
    int pci, sure_hits, weak_hits, layout;
    float sss, pss, level_db, cfo_hz;
};
struct scan_table {
    /* SSS scores summed over the captures, per root (nid2): the true cell adds up, noise averages out. */
    float sum[3][168];
    int sum_n[3];
    /* Strongest PSS of each root: metric and position (us from the start of its capture). */
    float pss_metric[3];
    int pss_us[3];
    int n;
    struct scan_cell cell[SCAN_MAX_CELLS];
};

/* fast64k: 64 KB of fast RAM for the hot buffers, or NULL to allocate them. 0 or -1 (no memory). */
int scan_dsp_init(void *fast64k);
/* Combined detection: up to max cells of the root that stand clearly above the others. Returns their count. */
struct scan_combined {
    int pci, captures;
    float score, floor;
};
int scan_combined_cells(const struct scan_table *t, int nid2, struct scan_combined *out, int max);

/* Diagnostics. */
enum { PROF_MIX, PROF_SPUR, PROF_PSS, PROF_SSS, PROF_N };
extern long scan_prof_us[PROF_N];
extern int scan_dec;                       /* capture rate in MS/s (default 20) */
extern int scan_mirror;                    /* 1 (default, as seen on the S31): conjugate the input */
extern float scan_best_sss, scan_best_second; /* best SSS since the last reset, accepted or not */
extern int scan_best_sss_pci;
extern float scan_best_pss[3], scan_best_cfo[3]; /* per root, since the last reset */
extern float scan_band_power;              /* sum of the 1 MHz part's mean power (LSB^2) per capture */
long scan_now_us(void);                    /* weak: returns 0 unless the application provides it */
/* words: S31 layout (I bits 9:0, Q bits 19:10). offset_hz: carrier - LO.
 * Returns the number of tones (spurs) removed. */
int scan_dsp_burst(const uint32_t *words, int n, float offset_hz, struct scan_table *t);
/* The last burst at 1 MS/s, both decimation phases, as searched. Valid until the next call. */
void scan_dsp_last(const float **x0, int *n0, const float **x1, int *n1);
