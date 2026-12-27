/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* A second look for a cell too weak to show in any single capture: the PSS averaged over captures, then the SSS
 * summed at that place. Plain C, also built on the PC. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define DEEP_CAPTURES 40
#define DEEP_SAMPLES 819 /* one 20 MS/s burst at 1 MS/s */
#define DEEP_TAPS 480
/* The board's clock against the cell's, -4 .. +4 us/s: over the seconds a search takes, the PSS slides. */
#define DEEP_DRIFTS 17

struct deep {
    int n;
    bool (*pause)(void); /* NULL, or called now and then during deep_find(); true: give up */
    float tap[DEEP_TAPS];
    int len[DEEP_CAPTURES][2];
    int64_t start_us[DEEP_CAPTURES];
    float x[DEEP_CAPTURES][2][2 * DEEP_SAMPLES]; /* the two decimation phases */
    float lag[DEEP_SAMPLES], sum[DEEP_DRIFTS][5000];
    int count[5000];
};

struct deep_hit {
    int pci;
    int start_us;       /* the PSS instant at the last capture, modulo 5000, in the time base of deep_add() */
    float score, second; /* the SSS sum of the best cell identity and of the next one */
    float cfo_hz, drift; /* drift: us/s */
    int64_t time_us;     /* when start_us holds: the last capture */
};

void deep_reset(struct deep *d);
/* Keep a 20 MS/s burst. offset_hz: carrier - LO; start_us: when its capture was asked for. Filtered here with a
 * sharper decimator than the search's: a weak cell must not get its neighbours' subcarriers aliased onto it. */
void deep_add(struct deep *d, const uint32_t *words, int n, float offset_hz, int64_t start_us);
/* The best candidate of root nid2 in the kept bursts. false: not clear enough to be worth reading. */
bool deep_find(struct deep *d, int nid2, struct deep_hit *hit);
