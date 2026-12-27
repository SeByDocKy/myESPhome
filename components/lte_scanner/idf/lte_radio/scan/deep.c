/* SPDX-License-Identifier: AGPL-3.0-or-later */
#include <math.h>
#include <string.h>

#include "cell_search.h"
#include "deep.h"

#define PI_F 3.14159265f
#define PERIOD 5000          /* us, and samples at 1 MS/s: the PSS repeats every half frame */
#define CFOS 11              /* offsets -15 .. +15 kHz */
#define CFO_STEP 3000.0f
#define LEAD 72              /* room for the SSS before the PSS */
#define FINE 3               /* steps of FINE_STEP each side of the PSS offset, for the SSS */
#define FINE_STEP 600.0f
#define DRIFT_STEP 0.5f /* us/s */
#define PAUSE_EVERY 8   /* captures */

/* A candidate is kept if it stands this far above the next one; calibrated on recorded and on noise captures. */
#ifndef DEEP_MIN_SCORE
#define DEEP_MIN_SCORE 6.0f
#endif
#ifndef DEEP_MIN_RATIO
#define DEEP_MIN_RATIO 1.22f
#endif

void deep_reset(struct deep *d)
{
    d->n = 0;
    float sum = 0;
    for (int k = 0; k < DEEP_TAPS; k++) { /* windowed sinc cut at 500 kHz, Hamming */
        const float t = k - (DEEP_TAPS - 1) / 2.0f, x = 2 * PI_F * 0.025f * t;
        d->tap[k] = sinf(x) / x * (0.54f - 0.46f * cosf(2 * PI_F * k / (DEEP_TAPS - 1)));
        sum += d->tap[k];
    }
    for (int k = 0; k < DEEP_TAPS; k++) d->tap[k] /= sum;
}

void deep_add(struct deep *d, const uint32_t *words, int n, float offset_hz, int64_t start_us)
{
    if (d->n >= DEEP_CAPTURES) return;
    float mi = 0, mq = 0;
    for (int k = 0; k < n; k++) mi += (float)((int32_t)(words[k] << 22) >> 22), mq += (float)((int32_t)(words[k] << 12) >> 22);
    mi /= n, mq /= n;
    /* carrier to 0 Hz; the offsets are whole multiples of 500 kHz, so 40 samples hold the turns */
    float turn[40][2];
    for (int k = 0; k < 40; k++) {
        const float a = -2 * PI_F * (float)fmod((double)offset_hz * k / 20.0e6, 1.0);
        turn[k][0] = cosf(a), turn[k][1] = sinf(a);
    }
    for (int h = 0; h < 2; h++) {
        float *x = d->x[d->n][h];
        int count = 0;
        for (int at = 19 + 10 * h; at < n && count < DEEP_SAMPLES; at += 20, count++) {
            float re = 0, im = 0;
            for (int t = 0; t < DEEP_TAPS; t++) {
                const int m = at + t - DEEP_TAPS / 2;
                if (m < 0 || m >= n) continue;
                /* conjugated, as the S31 delivers it */
                const float i = (float)((int32_t)(words[m] << 22) >> 22) - mi, q = mq - (float)((int32_t)(words[m] << 12) >> 22);
                const float *w = turn[m % 40];
                re += d->tap[t] * (i * w[0] - q * w[1]);
                im += d->tap[t] * (i * w[1] + q * w[0]);
            }
            x[2 * count] = re, x[2 * count + 1] = im;
        }
        d->len[d->n][h] = count;
    }
    d->start_us[d->n++] = start_us;
}

static int wrap(int64_t t)
{
    const int p = (int)(t % PERIOD);
    return p < 0 ? p + PERIOD : p;
}

/* The SSS coherent against the channel the PSS shows, summed over the captures for both halves of the frame.
 * Returns the captures used; the best group and the two best scores. */
/* Where capture k begins in the period of capture 0, once the drift is taken out. */
static int64_t since(const struct deep *d, int k, float drift)
{
    const int64_t t = d->start_us[k] - d->start_us[0];
    return t - llroundf(drift * (float)t * 1e-6f);
}

static int sss_sum(const struct deep *d, int nid2, int at, float drift, float cfo_hz, int *best, float *one, float *two)
{
    float score[2][168] = {{0}};
    /* sss_tones() takes the offset out from each symbol's own start: what it turns between the two is left. */
    const float turn = 2 * PI_F * cfo_hz * sss_lead_fdd / CS_FS, cr = cosf(turn), ci = sinf(turn);
    int used = 0;
    for (int k = 0; k < d->n; k++) {
        const int from = wrap(since(d, k, drift));
        int rel = (at - from + PERIOD) % PERIOD;
        float m_best = -1;
        int l_best = 0, h_best = 0;
        for (int h = 0; h < 2; h++) {
            for (int l = rel - 2; l <= rel + 2; l++) {
                if (l < LEAD || l + CS_PSS_LEN > d->len[k][h]) continue;
                float m;
                cs_pss_lags(d->x[k][h] + 2 * l, CS_PSS_LEN, nid2, cfo_hz, &m);
                if (m > m_best) m_best = m, l_best = l, h_best = h;
            }
        }
        if (m_best < 0) continue;
        const struct pss_cand c = {.nid2 = nid2, .pos = l_best, .cfo_hz = cfo_hz};
        float p[62][2], s[62][2], h[62][2], v[62][2], energy = 0;
        if (!sss_tones(d->x[k][h_best], d->len[k][h_best], &c, p, s)) continue;
        for (int t = 0; t < 62; t++) { /* H = Y conj(d) */
            float dr, di;
            cs_pss_value(nid2, t, &dr, &di);
            h[t][0] = p[t][0] * dr + p[t][1] * di;
            h[t][1] = p[t][1] * dr - p[t][0] * di;
        }
        for (int t = 0; t < 62; t++) { /* the channel smoothed over 7 tones, then Z = Y conj(H) */
            float re = 0, im = 0;
            for (int j = t - 3; j <= t + 3; j++)
                if (j >= 0 && j < 62) re += h[j][0], im += h[j][1];
            const float zr = s[t][0] * re + s[t][1] * im, zi = s[t][1] * re - s[t][0] * im;
            v[t][0] = zr * cr - zi * ci;
            v[t][1] = zr * ci + zi * cr;
            energy += v[t][0] * v[t][0] + v[t][1] * v[t][1];
        }
        if (energy <= 0) continue;
        const float g = 1.0f / sqrtf(energy);
        const int64_t half = (since(d, k, drift) + l_best - at + PERIOD / 2) / PERIOD;
        for (int nid1 = 0; nid1 < 168; nid1++)
            for (int sf = 0; sf < 2; sf++) {
                int8_t code[62];
                cs_sss_values(nid1, nid2, sf, code);
                float re = 0;
                for (int t = 0; t < 62; t++) re += code[t] * v[t][0];
                score[(sf + (int)half) & 1][nid1] += re * g;
            }
        used++;
    }
    if (!used) return 0;
    int nid1 = 0;
    float first = -1e9f, second = -1e9f;
    for (int h = 0; h < 2; h++)
        for (int k = 0; k < 168; k++) {
            const float v = score[h][k] / sqrtf(0.5f * used);
            if (v > first) second = first, first = v, nid1 = k;
            else if (v > second) second = v;
        }
    *best = nid1, *one = first, *two = second;
    return used;
}

bool deep_find(struct deep *d, int nid2, struct deep_hit *hit)
{
    memset(hit, 0, sizeof(*hit));
    if (d->n < 8) return false;

    /* 1. The PSS metric at each instant of the period, averaged over the captures that hold it, for every offset
     * and clock drift. */
    float best = 0, drift = 0;
    int at = -1, cfo = 0;
    for (int c = 0; c < CFOS; c++)
        for (int h = 0; h < 2; h++) {
            memset(d->sum, 0, sizeof(d->sum));
            for (int k = 0; k < d->n; k++) {
                if (k % PAUSE_EVERY == 0 && d->pause && d->pause()) return false;
                cs_pss_lags(d->x[k][h], d->len[k][h], nid2, (c - CFOS / 2) * CFO_STEP, d->lag);
                for (int r = 0; r < DEEP_DRIFTS; r++) {
                    const int from = wrap(since(d, k, (r - DEEP_DRIFTS / 2) * DRIFT_STEP));
                    for (int l = LEAD; l + CS_PSS_LEN <= d->len[k][h]; l++)
                        d->sum[r][(from + l) % PERIOD] += d->lag[l];
                }
            }
            for (int r = 0; r < DEEP_DRIFTS; r++) {
                const float rate = (r - DEEP_DRIFTS / 2) * DRIFT_STEP;
                memset(d->count, 0, sizeof(d->count));
                for (int k = 0; k < d->n; k++) {
                    const int from = wrap(since(d, k, rate));
                    for (int l = LEAD; l + CS_PSS_LEN <= d->len[k][h]; l++) d->count[(from + l) % PERIOD]++;
                }
                int most = 0;
                for (int p = 0; p < PERIOD; p++)
                    if (d->count[p] > most) most = d->count[p];
                for (int p = 0; p < PERIOD; p++) {
                    if (d->count[p] < 8 || 2 * d->count[p] < most) continue;
                    const float v = d->sum[r][p] / d->count[p];
                    if (v > best) best = v, at = p, cfo = c, drift = rate;
                }
            }
        }
    if (at < 0) return false;

    /* 2. The SSS at that place. The offset between SSS and PSS turns the result, and the PSS alone only gives it to
     * a few kHz: try it in steps around the search's best and keep the clearest identity. */
    int nid1 = 0, used = 0;
    float first = -1e9f, second = -1e9f, cfo_hz = 0;
    for (int fine = -FINE; fine <= FINE; fine++) {
        const float hz = (cfo - CFOS / 2) * CFO_STEP + fine * FINE_STEP;
        float one, two;
        int id;
        if (d->pause && d->pause()) return false;
        const int n = sss_sum(d, nid2, at, drift, hz, &id, &one, &two);
        if (n >= 8 && one > first) first = one, second = two, nid1 = id, used = n, cfo_hz = hz;
    }
    if (!used) return false;
    hit->pci = 3 * nid1 + nid2;
    /* where the PSS is by the last capture, the freshest instant to aim at */
    const int64_t span = d->start_us[d->n - 1] - d->start_us[0];
    hit->start_us = wrap(d->start_us[0] + at + llroundf(drift * (float)span * 1e-6f));
    hit->drift = drift;
    hit->time_us = d->start_us[d->n - 1];
    hit->score = first;
    hit->second = second;
    hit->cfo_hz = cfo_hz;
    return first >= DEEP_MIN_SCORE && first >= DEEP_MIN_RATIO * second;
}
