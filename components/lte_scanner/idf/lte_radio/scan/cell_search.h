/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Cell search at 1 MS/s: PSS (pss.c), SSS (sss.c), test bursts (synth.c). Plain C, also built on the PC. */
#ifndef CELL_SEARCH_H_
#define CELL_SEARCH_H_

#include <stdbool.h>
#include <stdint.h>

#define CS_RAW_HZ 16000000.0f	/* the capture rate */
#define CS_DEC 16
#define CS_FS (CS_RAW_HZ / CS_DEC)	/* the search rate */
#define CS_PSS_LEN 67		/* the useful symbol (66.7 us) at CS_FS */

/* A PSS peak: root, normalized |correlation|^2 (0..1), useful-part start (samples at CS_FS), offset (cell - LO). */
struct pss_cand {
	float metric, cfo_hz;
	int nid2, pos;
};
/* Per root up to CS_PSS_CANDS offsets (local maxima, strongest first: the true one or one of its Zadoff-Chu aliases,
 * +-2 or 3 subcarriers and a few samples off); best: the strongest root; floor: the mean over lags of the best metric. */
#define CS_PSS_CANDS 8
struct pss_hit {
	struct pss_cand cand[3][CS_PSS_CANDS];
	float floor;
	int best;
};

/* PSS subcarrier n (0..61): offset from the carrier (Hz) and value; the decimator's (CIC2 / d) response at f. */
float cs_tone_hz(int n);
void cs_pss_value(int nid2, int n, float *re, float *im);
float cs_cic_by(float f, int d);
#define cs_cic(f) cs_cic_by(f, CS_DEC)

#define CS_PSS_FLOATS 6144	/* two blocks of 24 KB, aligned to 8 bytes: the references' spectra (p) and work (w) */
void pss_init(float *p, float *w);
void pss_refs(bool nr);	/* the references: LTE's (pss_init) or 5G NR's */
/* Raw receive words (I bits 19:10, Q 9:0) from sample phase: mean removed, CIC2 / 16; complex (re, im) pairs. */
int cs_decimate_by(const uint32_t *words, int n, int d, int phase, float *out); /* CIC2 / d */
#define cs_decimate(words, n, phase, out) cs_decimate_by(words, n, CS_DEC, phase, out)
/* The best PSS metric of root nid2 at offset cfo_hz over all positions of x (1 MS/s). */
float cs_pss_peak(const float *x, int n, int nid2, float cfo_hz);
/* Every lag of n (<= 1024) samples, all roots, offsets up to +-shifts x 4.88 kHz (CS_SHIFTS_WIDE: +-53.7 kHz);
 * _at: offsets center + s x step in FFT bins. */
#define CS_SHIFTS_WIDE 11
void pss_search_at(const float *x, int n, int center, int step, int shifts, struct pss_hit *hit);
#define pss_search(x, n, shifts, hit) pss_search_at(x, n, 0, 5, shifts, hit)
/* The candidate at pos +-2 and its offset to tens of Hz (metric 0: out of the burst). */
void pss_refine(const float *x, int n, struct pss_cand *c);
/* The metric of root nid2 at offset cfo_hz for every start position: n - CS_PSS_LEN + 1 values into out. */
void cs_pss_lags(const float *x, int n, int nid2, float cfo_hz, float *out);
/* FDD normal CP: the 62 tones of the PSS at pss->pos and of the SSS before it. false: out of the burst. */
/* The SSS of a frame half (sf 0 or 1 for 5), as 62 +-1. */
void cs_sss_values(int nid1, int nid2, int sf, int8_t d[62]);
extern const float sss_lead_fdd; /* from the SSS's useful start to the PSS's, samples at CS_FS */
bool sss_tones(const float *x, int n, const struct pss_cand *pss, float p[62][2], float s[62][2]);

/* SSS (36.211 6.11.2) for a refined PSS: the four timings (FDD/TDD x normal/extended CP), all 168 groups, both
 * halves of the frame, coherent against the PSS. metric 0..1; second: the best other hypothesis. */
enum cs_layout { CS_FDD_NORMAL, CS_FDD_EXT, CS_TDD_NORMAL, CS_TDD_EXT };
struct sss_hit {
	float metric, second;
	int nid1, sf; /* sf: 0 (the PSS is in subframe 0, TDD: 1) or 5 (6) */
	enum cs_layout layout;
};
void sss_detect(const float *x, int n, const struct pss_cand *pss, struct sss_hit *hit);
/* FDD normal CP: the metric of each of the 168 groups (better half of the frame). false: SSS out of the burst. */
bool sss_scores(const float *x, int n, const struct pss_cand *pss, float score[168]);

/* One root's candidates on a burst decimated at both phases (x1: 8 raw samples later): each refined, the better
 * phase's SSS; the strongest SSS wins. 2: a cell (SSS >= CS_SSS_MIN and 1.8 x the next hypothesis); 1: maybe one
 * (>= CS_SSS_WEAK and 2 x; a weak or same-frequency cell, but strong cells 100-500 kHz away fake these with a wrong
 * PCI: keep only if its MIB's CRC agrees); 0: none. */
#define CS_PSS_MIN 0.3f	/* worth an SSS (noise <= 0.26 in the probe flight) */
#define CS_SSS_MIN 0.4f	/* noise and off-raster PSS peaks <= 0.24 on the PC */
#define CS_SSS_WEAK 0.2f
struct cs_ident {
	struct pss_cand pss;
	struct sss_hit sss;
	int pci;
	bool half;
};
int cs_identify(const float *x0, int n0, const float *x1, int n1, const struct pss_cand *cands,
		struct cs_ident *out);

/* 5G NR (nr.c), in units of 15 kHz subcarriers: with 30 kHz ones (u = 2) half the decimation, every offset x 2. */
#define NR_DEC 6
#define NR_FS (CS_RAW_HZ / NR_DEC)
#define NR_PSS_LEN 177
struct nr_cell {
	int pci, ssb, sfn;	/* ssb: the block's index (beam) */
	int kssb, scs, coreset0, ss0;	/* the MIB; scs: of SIB1 (kHz); kssb >= 24: no SIB1 here */
	bool barred, mib;	/* mib: the PBCH's CRC agrees (else only pci and sss count) */
	float sss, cfo_hz, signal_db, snr_db;	/* cfo_hz: SSB centre - expected */
};
void nr_mseq(int8_t x[127], int tap, unsigned init);	/* x(i + 7) = x(i + tap) + x(i), as +-1 */
int nr_pss_value(int nid2, int n);	/* +-1, on tone n - 64 from the SSB's centre */
/* Raw words from sample from, moved by -hz, mean removed, CIC2 / d: up to max complex samples; their count. */
int nr_mix(const uint32_t *words, int n, int from, int d, float hz, float *out, int max);
/* The SSB hz off the LO whose PSS (root nid2) starts near raw sample at (+-2500 / u): offset and time refined, SSS, PBCH.
 * mem: scan_work (all used). 0: no SSS; 1: SSS; 2: MIB. */
int nr_ssb(const uint32_t *words, int n, int at, int nid2, float hz, int u, float *mem[2], struct nr_cell *out);

/* Test bursts (16 MS/s words): PSS and SSS of cell pci (frame half sf 0/5, FDD normal CP) with the PSS's useful
 * part at sample at, offset cfo_hz, amplitude amp, complex white noise of rms noise per component. */
float cs_gauss(uint32_t *seed);
void cs_synth_words(uint32_t *words, int n, int at, int pci, int sf, float cfo_hz, float amp, float noise,
		    uint32_t *seed);
#endif
