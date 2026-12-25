/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Diagnostic: keep the first captures of a read, and print them on the console if the read fails, so that the
 * same decoder can be run on them on a PC. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define DUMP_CAPTURES 40

/* Start recording a read. false: no memory. */
bool dump_reset(void);
/* One capture of n raw words (n even), as given to the decoder. Ignored once DUMP_CAPTURES are kept. */
void dump_add(const uint32_t *words, int n, int offset_us, int64_t t_us);
/* Print what was kept, then free it. stop() is polled: true gives up. */
void dump_print(int pci, int nrb, bool (*stop)(void));
void dump_free(void);
