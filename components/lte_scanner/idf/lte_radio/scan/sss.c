/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* SSS detection (36.211 6.11.2): the 62 tones of the symbol before the PSS (by layout), against the PSS's tones as
 * the channel; every group and frame half. Plain C. */
#include <math.h>
#include <string.h>

#include "cell_search.h"
#include "fastmath.h"

static const float two_pi = 6.28318530718f;
/* The SSS's useful start before the PSS's, in samples at CS_FS: FDD normal, FDD extended, TDD normal, TDD extended. */
static const float sss_lead[4] = {71.354f, 83.333f, 214.583f, 250.0f};

/* The m-sequences s~, c~, z~ (x(0..4) = 0 0 0 0 1), as +-1. */
static void msequences(int8_t s[31], int8_t c[31], int8_t z[31])
{
	uint8_t xs[31] = {0, 0, 0, 0, 1}, xc[31] = {0, 0, 0, 0, 1}, xz[31] = {0, 0, 0, 0, 1};
	for (int i = 0; i < 26; i++) {
		xs[i + 5] = (xs[i + 2] + xs[i]) & 1;
		xc[i + 5] = (xc[i + 3] + xc[i]) & 1;
		xz[i + 5] = (xz[i + 4] + xz[i + 2] + xz[i + 1] + xz[i]) & 1;
	}
	for (int i = 0; i < 31; i++) s[i] = 1 - 2 * xs[i], c[i] = 1 - 2 * xc[i], z[i] = 1 - 2 * xz[i];
}

void cs_sss_values(int nid1, int nid2, int sf, int8_t d[62])
{
	int8_t s[31], c[31], z[31];
	msequences(s, c, z);
	const int q1 = nid1 / 30, q = (nid1 + q1 * (q1 + 1) / 2) / 30, m = nid1 + q * (q + 1) / 2;
	const int m0 = m % 31, m1 = (m0 + m / 31 + 1) % 31;
	for (int n = 0; n < 31; n++) {
		const int s0 = s[(n + m0) % 31], s1 = s[(n + m1) % 31];
		const int c0 = c[(n + nid2) % 31], c1 = c[(n + nid2 + 3) % 31];
		const int z0 = z[(n + m0 % 8) % 31], z1 = z[(n + m1 % 8) % 31];
		d[2 * n] = (int8_t)((sf ? s1 : s0) * c0);
		d[2 * n + 1] = (int8_t)(sf ? s0 * c1 * z1 : s1 * c1 * z0);
	}
}

/* The 62 tones of the symbol whose useful part starts at t (samples, fractional), offset removed. */
static bool tones(const float *x, int n, float t, float cfo, float y[62][2])
{
	const int i0 = (int)lroundf(t);
	if (i0 < 0 || i0 + CS_PSS_LEN > n) return false;
	for (int k = 0; k < 62; k++) {
		const float f = (cs_tone_hz(k) + cfo) / CS_FS;
		float re = 0, im = 0;
		for (int m = 0; m < CS_PSS_LEN; m++) {
			const float a = -two_pi * f * ((float)(i0 + m) - t), c = cosf(a), s = sinf(a);
			const float xr = x[2 * (i0 + m)], xi = x[2 * (i0 + m) + 1];
			re += xr * c - xi * s;
			im += xr * s + xi * c;
		}
		y[k][0] = re;
		y[k][1] = im;
	}
	return true;
}

void sss_detect(const float *x, int n, const struct pss_cand *pss, struct sss_hit *hit)
{
	float h[62][2], y[62][2], zr[62], zi[62];
	memset(hit, 0, sizeof(*hit));
	if (!tones(x, n, (float)pss->pos, pss->cfo_hz, h)) return;
	for (int k = 0; k < 62; k++) { /* H = Y conj(d) */
		float dr, di;
		cs_pss_value(pss->nid2, k, &dr, &di);
		const float hr = h[k][0] * dr + h[k][1] * di, hi = h[k][1] * dr - h[k][0] * di;
		h[k][0] = hr;
		h[k][1] = hi;
	}
	for (int layout = 0; layout < 4; layout++) {
		if (!tones(x, n, (float)pss->pos - sss_lead[layout], pss->cfo_hz, y)) continue;
		float energy = 0;
		for (int k = 0; k < 62; k++) { /* Z = Y conj(H) */
			zr[k] = y[k][0] * h[k][0] + y[k][1] * h[k][1];
			zi[k] = y[k][1] * h[k][0] - y[k][0] * h[k][1];
			energy += zr[k] * zr[k] + zi[k] * zi[k];
		}
		if (energy <= 0) continue;
		for (int nid1 = 0; nid1 < 168; nid1++) {
			for (int sf = 0; sf < 2; sf++) {
				int8_t d[62];
				cs_sss_values(nid1, pss->nid2, sf, d);
				float re = 0, im = 0;
				for (int k = 0; k < 62; k++) re += d[k] * zr[k], im += d[k] * zi[k];
				const float v = (re * re + im * im) / (62.0f * energy);
				if (v > hit->metric) {
					hit->second = hit->metric;
					hit->metric = v;
					hit->nid1 = nid1;
					hit->sf = 5 * sf;
					hit->layout = (enum cs_layout)layout;
				} else if (v > hit->second) {
					hit->second = v;
				}
			}
		}
	}
}

int cs_identify(const float *x0, int n0, const float *x1, int n1, const struct pss_cand *cands,
		struct cs_ident *out)
{
	memset(out, 0, sizeof(*out));
	for (int c = 0; c < CS_PSS_CANDS && cands[c].metric > 0; c++) {
		struct pss_cand a = cands[c], b = cands[c];
		pss_refine(x0, n0, &a);
		pss_refine(x1, n1, &b);
		const bool half = b.metric > a.metric;
		struct sss_hit s;
		sss_detect(half ? x1 : x0, half ? n1 : n0, half ? &b : &a, &s);
		if (s.metric > out->sss.metric) {
			out->pss = half ? b : a;
			out->sss = s;
			out->half = half;
		}
	}
	out->pci = 3 * out->sss.nid1 + out->pss.nid2;
	const float m = out->sss.metric, second = out->sss.second;
	return m >= CS_SSS_MIN && m >= 1.8f * second ? 2 : m >= CS_SSS_WEAK && m >= 2.0f * second ? 1 : 0;
}

const float sss_lead_fdd = 71.354f;

bool sss_tones(const float *x, int n, const struct pss_cand *pss, float p[62][2], float s[62][2])
{
	return tones(x, n, (float)pss->pos, pss->cfo_hz, p) && tones(x, n, (float)pss->pos - sss_lead[0], pss->cfo_hz, s);
}

/* Added for combining several captures. */
bool sss_scores(const float *x, int n, const struct pss_cand *pss, float score[168])
{
	float h[62][2], y[62][2], zr[62], zi[62], energy = 0;
	if (!tones(x, n, (float)pss->pos, pss->cfo_hz, h) || !tones(x, n, (float)pss->pos - sss_lead[0], pss->cfo_hz, y))
		return false;
	for (int k = 0; k < 62; k++) {
		float dr, di;
		cs_pss_value(pss->nid2, k, &dr, &di);
		const float hr = h[k][0] * dr + h[k][1] * di, hi = h[k][1] * dr - h[k][0] * di;
		zr[k] = y[k][0] * hr + y[k][1] * hi;
		zi[k] = y[k][1] * hr - y[k][0] * hi;
		energy += zr[k] * zr[k] + zi[k] * zi[k];
	}
	if (energy <= 0) return false;
	for (int nid1 = 0; nid1 < 168; nid1++) {
		score[nid1] = 0;
		for (int sf = 0; sf < 2; sf++) {
			int8_t d[62];
			cs_sss_values(nid1, pss->nid2, sf, d);
			float re = 0, im = 0;
			for (int k = 0; k < 62; k++) re += d[k] * zr[k], im += d[k] * zi[k];
			const float v = (re * re + im * im) / (62.0f * energy);
			if (v > score[nid1]) score[nid1] = v;
		}
	}
	return true;
}
