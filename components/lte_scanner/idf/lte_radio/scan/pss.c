/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* PSS search (36.211 6.11.1.1) at 1 MS/s: the three roots against a decimated burst at every lag over +-53.7 kHz,
 * as FFT correlations (the offsets: the reference spectrum moved by 5 bins, 4.88 kHz); then a direct refinement at
 * the winner (block phases: the offset to tens of Hz). Plain C: the same file runs in the PC test. */
#include <math.h>
#include <string.h>

#include "cell_search.h"
#include "fastmath.h"

void fft1024_fwd(float *data); /* lte_phy (esp-dsp radix 4): forward, in place, natural order */

enum { nfft = 1024, nshift = CS_SHIFTS_WIDE, nblk = 4 };
static const float two_pi = 6.28318530718f;
static const int roots[3] = {25, 29, 34};

static float *g_p;	/* [3][nfft][2]: the references' spectra */
static float *g_w;	/* [nfft][2] work, [nfft][2] conj(X), [nfft] 1 / window energy, [nfft] lag maxima */
#ifndef CS_REF_LEN	/* NR_PSS_LEN where pss_refs(true) is used */
#define CS_REF_LEN CS_PSS_LEN
#endif
static float g_ref[3][CS_REF_LEN][2];	/* unit energy, decimator response included */
static int g_len;	/* samples of a reference, at g_fs */
static float g_fs;
static int g_dir;	/* +1 when fft1024_fwd puts e^{+j 2 pi 5 n / N} at bin 5 */

void nr_mseq(int8_t x[127], int tap, unsigned init)
{
	for (int i = 0; i < 127; i++, init = init >> 1 | ((init >> tap ^ init) & 1U) << 6) x[i] = init & 1U ? -1 : 1;
}

int nr_pss_value(int nid2, int n)
{
	static int8_t x[127];
	if (!x[0]) nr_mseq(x, 4, 0x76);
	return x[(n + 43 * nid2) % 127];
}

float cs_tone_hz(int n) { return (n < 31 ? n - 31 : n - 30) * 15000.0f; }

void cs_pss_value(int nid2, int n, float *re, float *im)
{
	const int u = roots[nid2], e = n < 31 ? n * (n + 1) : (n + 1) * (n + 2);
	const float a = -(float)M_PI * (float)((u * e) % 126) / 63.0f;
	*re = cosf(a);
	*im = sinf(a);
}

float cs_cic_by(float f, int d)
{
	const float x = (float)M_PI * f / CS_RAW_HZ;
	const float h = fabsf(x) < 1e-9f ? 1.0f : sinf(x * d) / (d * sinf(x));
	return h * h;
}

void pss_init(float *mem_p, float *mem_w)
{
	g_p = mem_p;
	g_w = mem_w;
	pss_refs(false);
}

void pss_refs(bool nr)
{
	g_len = nr ? NR_PSS_LEN : CS_PSS_LEN;
	g_fs = nr ? NR_FS : CS_FS;
	for (int r = 0; r < 3; r++) {
		float energy = 0;
		for (int m = 0; m < g_len; m++) {
			float re = 0, im = 0;
			for (int n = 0; n < (nr ? 127 : 62); n++) {
				float dr = 0, di = 0;
				if (nr) dr = nr_pss_value(r, n);
				else cs_pss_value(r, n, &dr, &di);
				const float f = nr ? (float)(n - 64) * 15000.0f : cs_tone_hz(n);
				const float h = cs_cic_by(f, nr ? NR_DEC : CS_DEC), a = two_pi * f * (float)m / g_fs;
				re += h * (dr * cosf(a) - di * sinf(a));
				im += h * (dr * sinf(a) + di * cosf(a));
			}
			g_ref[r][m][0] = re;
			g_ref[r][m][1] = im;
			energy += re * re + im * im;
		}
		const float g = 1.0f / sqrtf(energy);
		float *p = g_p + 2 * nfft * r;
		memset(p, 0, sizeof(float) * 2 * nfft);
		for (int m = 0; m < g_len; m++) {
			g_ref[r][m][0] *= g;
			g_ref[r][m][1] *= g;
			p[2 * m] = g_ref[r][m][0];
			p[2 * m + 1] = g_ref[r][m][1];
		}
		fft1024_fwd(p);
	}
	/* Which way a positive offset moves the spectrum. */
	for (int i = 0; i < nfft; i++) {
		g_w[2 * i] = cosf(two_pi * 5.0f * (float)i / nfft);
		g_w[2 * i + 1] = sinf(two_pi * 5.0f * (float)i / nfft);
	}
	fft1024_fwd(g_w);
	g_dir = g_w[10] * g_w[10] + g_w[11] * g_w[11] > 1e3f ? 1 : -1;
}

int cs_decimate_by(const uint32_t *words, int n, int d, int phase, float *out)
{
	const int taps = 2 * d - 1;
	int32_t si = 0, sq = 0;
	for (int k = 0; k < n; k++) {
		si += (int32_t)(words[k] << 12) >> 22;
		sq += (int32_t)(words[k] << 22) >> 22;
	}
	const float mi = (float)si / (float)n, mq = (float)sq / (float)n, scale = 1.0f / (float)(d * d);
	int count = 0;
	for (int base = phase; base + taps <= n; base += d, count++) {
		int32_t ai = 0, aq = 0;
		for (int t = 0; t < taps; t++) {
			const int w = t < d ? t + 1 : taps - t;
			ai += w * ((int32_t)(words[base + t] << 12) >> 22);
			aq += w * ((int32_t)(words[base + t] << 22) >> 22);
		}
		out[2 * count] = (float)ai * scale - mi;
		out[2 * count + 1] = (float)aq * scale - mq;
	}
	return count;
}

void pss_search_at(const float *x, int n, int center, int step, int shifts, struct pss_hit *hit)
{
	memset(hit, 0, sizeof(*hit));
	if (n > nfft) n = nfft;
	if (shifts > nshift) shifts = nshift;
	const int lags = n - g_len + 1;
	if (lags <= 0 || !g_p) return;
	float *work = g_w, *xc = g_w + 2 * nfft, *inv_e = g_w + 4 * nfft, *lagmax = g_w + 5 * nfft;
	memset(xc, 0, sizeof(float) * 2 * nfft);
	memcpy(xc, x, sizeof(float) * 2 * n);
	fft1024_fwd(xc);
	for (int k = 0; k < nfft; k++) xc[2 * k + 1] = -xc[2 * k + 1];
	/* 1 / window energy per lag. */
	float energy = 0, quiet = 1e-9f;	/* below it the running sum is rounding only (silence after a strong part) */
	for (int k = 0; k < 2 * n; k++) quiet += 1e-5f * x[k] * x[k];
	for (int m = 0; m < g_len - 1; m++) energy += x[2 * m] * x[2 * m] + x[2 * m + 1] * x[2 * m + 1];
	for (int l = 0; l < lags; l++) {
		const float *e = x + 2 * (l + g_len - 1);
		energy += e[0] * e[0] + e[1] * e[1];
		inv_e[l] = energy > quiet ? 1.0f / (energy * (float)nfft * (float)nfft) : 0.0f;
		energy -= x[2 * l] * x[2 * l] + x[2 * l + 1] * x[2 * l + 1];
	}
	memset(lagmax, 0, sizeof(float) * lags);
	float best[3][2 * nshift + 1] = {{0}};
	int at[3][2 * nshift + 1] = {{0}};
	for (int r = 0; r < 3; r++) {
		const float *p = g_p + 2 * nfft * r;
		for (int s = -shifts; s <= shifts; s++) {
			/* |IFFT(X conj(Q))| = |FFT(conj(X) Q)|, Q = P moved by the offset. */
			const int shift = g_dir * (center + s * step);
			for (int k = 0; k < nfft; k++) {
				const float *q = p + 2 * ((k - shift) & (nfft - 1));
				work[2 * k] = xc[2 * k] * q[0] - xc[2 * k + 1] * q[1];
				work[2 * k + 1] = xc[2 * k] * q[1] + xc[2 * k + 1] * q[0];
			}
			fft1024_fwd(work);
			float b = 0;
			int bl = 0;
			for (int l = 0; l < lags; l++) {
				const float v = (work[2 * l] * work[2 * l] + work[2 * l + 1] * work[2 * l + 1]) * inv_e[l];
				if (v > lagmax[l]) lagmax[l] = v;
				if (v > b) b = v, bl = l;
			}
			best[r][s + nshift] = b;
			at[r][s + nshift] = bl;
		}
	}
	float floor_sum = 0;
	for (int l = 0; l < lags; l++) floor_sum += lagmax[l];
	hit->floor = (float)(floor_sum / lags);
	int br = 0, bs = 0;
	for (int r = 0; r < 3; r++)
		for (int s = 0; s < 2 * nshift + 1; s++)
			if (best[r][s] > best[br][bs]) br = r, bs = s;
	const float hz_bin = g_fs / (float)nfft;
	/* Per root the strongest local maxima over the offsets (the true one and its Zadoff-Chu aliases), best first. */
	for (int r = 0; r < 3; r++) {
		for (int s = 0; s < 2 * nshift + 1; s++) {
			const float v = best[r][s];
			if ((s > 0 && best[r][s - 1] > v) || (s < 2 * nshift && best[r][s + 1] >= v)) continue;
			int i = CS_PSS_CANDS;
			while (i > 0 && hit->cand[r][i - 1].metric < v) i--;
			if (i == CS_PSS_CANDS) continue;
			memmove(&hit->cand[r][i + 1], &hit->cand[r][i], sizeof(struct pss_cand) * (CS_PSS_CANDS - 1 - i));
			hit->cand[r][i] = (struct pss_cand){.metric = v, .cfo_hz = (float)(center + (s - nshift) * step) * hz_bin, .nid2 = r,
							   .pos = at[r][s]};
		}
	}
	hit->best = br;
}

/* The 4 block sums of x[lag..] against reference r turned by cfo. */
static float block_sums(const float *x, int nid2, float cfo, float s[nblk][2])
{
	float energy = 0;
	for (int b = 0; b < nblk; b++) {
		float re = 0, im = 0;
		for (int m = b * g_len / nblk; m < (b + 1) * g_len / nblk; m++) {
			const float a = two_pi * cfo * (float)m / g_fs, c = cosf(a), sn = sinf(a);
			const float pr = g_ref[nid2][m][0] * c - g_ref[nid2][m][1] * sn;
			const float pi = g_ref[nid2][m][0] * sn + g_ref[nid2][m][1] * c;
			const float xr = x[2 * m], xi = x[2 * m + 1];
			re += xr * pr + xi * pi; /* x conj(p) */
			im += xi * pr - xr * pi;
			energy += xr * xr + xi * xi;
		}
		s[b][0] = re;
		s[b][1] = im;
	}
	return energy;
}

static float block_metric(float s[nblk][2], float energy)
{
	float re = 0, im = 0;
	for (int b = 0; b < nblk; b++) re += s[b][0], im += s[b][1];
	return energy > 1e-9f ? (re * re + im * im) / energy : 0.0f;
}

void pss_refine(const float *x, int n, struct pss_cand *c)
{
	const float dt = (float)(g_len / nblk) / g_fs;
	int best = -1;
	float bm = 0, s[nblk][2];
	for (int l = c->pos - 2; l <= c->pos + 2; l++) {
		if (l < 0 || l + g_len > n) continue;
		const float m = block_metric(s, block_sums(x + 2 * l, c->nid2, c->cfo_hz, s));
		if (m > bm) bm = m, best = l;
	}
	if (best < 0) {
		c->metric = 0;
		return;
	}
	for (int it = 0; it < 2; it++) {
		(void)block_sums(x + 2 * best, c->nid2, c->cfo_hz, s);
		float re = 0, im = 0;
		for (int b = 0; b + 1 < nblk; b++) {
			re += s[b + 1][0] * s[b][0] + s[b + 1][1] * s[b][1];
			im += s[b + 1][1] * s[b][0] - s[b + 1][0] * s[b][1];
		}
		c->cfo_hz += atan2f(im, re) / (two_pi * dt);
		c->metric = block_metric(s, block_sums(x + 2 * best, c->nid2, c->cfo_hz, s));
	}
	c->pos = best;
}

void cs_pss_lags(const float *x, int n, int nid2, float cfo_hz, float *out)
{
	float ref[CS_REF_LEN][2];
	for (int m = 0; m < g_len; m++) {
		const float a = two_pi * cfo_hz * (float)m / g_fs, c = cosf(a), sn = sinf(a);
		ref[m][0] = g_ref[nid2][m][0] * c - g_ref[nid2][m][1] * sn;
		ref[m][1] = g_ref[nid2][m][0] * sn + g_ref[nid2][m][1] * c;
	}
	float energy = 0;
	for (int m = 0; m < g_len - 1; m++) energy += x[2 * m] * x[2 * m] + x[2 * m + 1] * x[2 * m + 1];
	for (int l = 0; l + g_len <= n; l++) {
		const float *e = x + 2 * (l + g_len - 1);
		energy += e[0] * e[0] + e[1] * e[1];
		float re = 0, im = 0;
		for (int m = 0; m < g_len; m++) {
			const float xr = x[2 * (l + m)], xi = x[2 * (l + m) + 1];
			re += xr * ref[m][0] + xi * ref[m][1]; /* x conj(ref) */
			im += xi * ref[m][0] - xr * ref[m][1];
		}
		out[l] = energy > 1e-9f ? (re * re + im * im) / energy : 0.0f;
		energy -= x[2 * l] * x[2 * l] + x[2 * l + 1] * x[2 * l + 1];
	}
}

float cs_pss_peak(const float *x, int n, int nid2, float cfo_hz)
{
	float s[nblk][2], best = 0;
	for (int l = 0; l + g_len <= n; l++) best = fmaxf(best, block_metric(s, block_sums(x + 2 * l, nid2, cfo_hz, s)));
	return best;
}

/* A small generator of our own (rand_r differs between C libraries): the same bursts on the PC and the chip. */
static float uniform(uint32_t *seed)
{
	*seed = *seed * 1664525U + 1013904223U;
	return ((float)(*seed >> 8) + 0.5f) / 16777216.0f;
}

float cs_gauss(uint32_t *seed)
{
	const float u1 = uniform(seed), u2 = uniform(seed);
	return sqrtf(-2.0f * logf(u1)) * cosf(two_pi * u2);
}
