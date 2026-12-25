/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Diagnostic: the narrow lines that stand out of the captured spectrum (interference from the board itself). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SPUR_NFFT 4096
#define SPUR_TOP 4

struct spur {
    float offset_hz; /* from the LO */
    float db;        /* over the median level around it */
};

bool spur_reset(void); /* false: no memory */
void spur_add(const uint32_t *words, int n, float sample_rate);
int spur_top(struct spur out[SPUR_TOP]); /* strongest first; returns how many */
