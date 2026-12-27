/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* MIB and SIB1 of one FDD cell from 20 MS/s bursts (receive only). Single precision, no ESP dependency. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A burst starts SIB_LEAD_US + (-offset_us) before the subframe: the caller aims at a subframe whose PSS it
 * found, SIB_LEAD_US early, then adds offset_us (0: symbols 0..9, 360: symbols 5..13). */
#define SIB_LEAD_US 60
#define SIB_PSS_IN_SUBFRAME_US 433
#define SIB_LATE_US 360

enum sib_event { SIB_NOTHING, SIB_GOT_MIB, SIB_GOT_DCI, SIB_GOT_SIB1 };

struct sib_info {
    /* MIB */
    int nrb, ports, phich_res, phich_ext, sfn;
    /* SIB1 scheduling */
    int rb_start, rb_len, mcs, tbs;
    int distributed, gap2; /* rb_start/rb_len then count virtual blocks, scattered over the band */
    /* SIB1 */
    int plmns;
    char mcc[6][4], mnc[6][4];
    unsigned tac, band;
    uint32_t cell_id;
    int q_rxlevmin_dbm, barred;
    /* progress */
    int captures, sf0_captures, sib_captures;
    float cfo_hz; /* carrier offset being corrected */
    int len;
    uint8_t raw[132];
};

/* Start over on a cell. nrb: resource blocks of the carrier, 75 (15 MHz; LO 1.5 MHz under it) or 100 (20 MHz;
 * LO on it). work: 64 KB of scratch, free to be overwritten between calls by nobody else while
 * sib_feed() runs; nothing is kept in it between calls. 0, or -1 (no memory). */
int sib_begin(int pci, int nrb, void *work);
/* Right after sib_begin(). carrier_hz: the cell's frequency. phase_time_us: when the pss_phase_us given to
 * sib_next() was measured. hint_hz: the carrier offset to expect, 0 if unknown. The crystal that makes the
 * offset also makes the cell slide in time, by offset / carrier_hz: several us a second when warm. */
void sib_expect(double carrier_hz, int64_t phase_time_us, float hint_hz);
/* One burst. call_us: the time the capture was asked for, on a monotonic microsecond clock. */
enum sib_event sib_feed(const uint32_t *words, int n, int offset_us, int64_t call_us);
/* When to ask for the next burst: the first suitable instant after now_us. pss_phase_us: the call time, modulo
 * 5000, at which a capture would start on the PSS. Sets *offset_us. */
int64_t sib_next(int64_t now_us, int pss_phase_us, int *offset_us);
/* After the MIB: the cell's reference signals in one burst, asked for like the others. *signal and *noise are
 * the powers per resource element, linear, 1 being a full scale tone at the receiver gain of that burst.
 * false: the MIB is not read yet, or the burst does not show the cell clearly. */
bool sib_measure(const uint32_t *words, int n, int offset_us, int64_t call_us, float *signal, float *noise);
const struct sib_info *sib_get(void);
