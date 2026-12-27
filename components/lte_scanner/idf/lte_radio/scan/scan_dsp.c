/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Mix the carrier to 0 Hz, decimate to 1 MS/s, remove spurs, then NoModem's PSS/SSS search. */
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "scan_dsp.h"
#include "fastmath.h"

#define TWO_PI 6.28318530718f
#define NFFT_MAX 2048       /* a capture is 2046 samples at 1 MS/s */
#define X_MAX (SCAN_RAW_MAX / SCAN_DEC_MIN + 1)

long scan_prof_us[PROF_N];
int scan_mirror = 1, scan_dec = 20;
float scan_best_sss, scan_best_second;
int scan_best_sss_pci;
float scan_best_pss[3], scan_best_cfo[3], scan_band_power;
__attribute__((weak)) long scan_now_us(void) { return 0; }
#define PROF(slot, call) do { const long t0_ = scan_now_us(); call; scan_prof_us[slot] += scan_now_us() - t0_; } while (0)

static float *g_tw;          /* e^(-j 2 pi k / NFFT_MAX), k < NFFT_MAX / 2 */
static float *g_x0, *g_x1;   /* 1 MS/s, two decimation phases */
static float *g_spec;        /* spur search: shares the PSS work buffer */
static int g_n0, g_n1;

/* In place, forward, natural order; n a power of two <= NFFT_MAX. */
static void fft(float *d, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float r = d[2 * i], q = d[2 * i + 1];
            d[2 * i] = d[2 * j], d[2 * i + 1] = d[2 * j + 1];
            d[2 * j] = r, d[2 * j + 1] = q;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int half = len / 2, step = NFFT_MAX / len;
        for (int i = 0; i < n; i += len) {
            for (int k = 0; k < half; k++) {
                const float wr = g_tw[2 * k * step], wi = g_tw[2 * k * step + 1];
                float *a = d + 2 * (i + k), *b = a + 2 * half;
                const float tr = b[0] * wr - b[1] * wi, ti = b[0] * wi + b[1] * wr;
                b[0] = a[0] - tr, b[1] = a[1] - ti;
                a[0] += tr, a[1] += ti;
            }
        }
    }
}

void fft1024_fwd(float *data) { fft(data, 1024); } /* used by pss.c */

_Static_assert(NFFT_MAX * 4 + 2 * 2 * X_MAX * 4 + CS_PSS_FLOATS * 4 <= 65536, "hot buffers fit 64 KB");

/* The reference spectra are only read: PSRAM behind the cache will do, and internal RAM is short (with
 * ESPHome's psram: component malloc() only gives that). */
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static void *get_references(size_t bytes)
{
    return heap_caps_malloc_prefer(bytes, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
}
#else
static void *get_references(size_t bytes) { return malloc(bytes); }
#endif

int scan_dsp_init(void *fast64k)
{
    static float *p; /* kept: a second call only rebuilds what sits in fast64k, after someone borrowed it */
    float *fast = fast64k ? fast64k : malloc(65536);
    if (!p) p = get_references(sizeof(float) * CS_PSS_FLOATS);
    if (!fast || !p) return -1;
    float *w = fast; /* FFT work first: the hottest */
    g_tw = w + CS_PSS_FLOATS;
    g_x0 = g_tw + NFFT_MAX;
    g_x1 = g_x0 + 2 * X_MAX;
    for (int k = 0; k < NFFT_MAX / 2; k++) {
        g_tw[2 * k] = cosf(TWO_PI * k / NFFT_MAX);
        g_tw[2 * k + 1] = -sinf(TWO_PI * k / NFFT_MAX);
    }
    g_spec = w; /* CS_PSS_FLOATS >= 2 * NFFT_MAX; never used at the same time */
    pss_init(p, w);
    return 0;
}

static inline int word_i(uint32_t w) { return (int32_t)(w << 22) >> 22; }
static inline int word_q(uint32_t w) { return (int32_t)(w << 12) >> 22; }

/* Mix the carrier to 0 Hz and decimate (CIC2) at two phases, sample by sample: no large buffer. */
static void mix_decimate(const uint32_t *words, int n, float offset_hz, int *n0, int *n1)
{
    enum { RING = 128 };
    _Static_assert(2 * SCAN_DEC_MAX <= RING, "ring holds the filter");
    const int d = scan_dec, taps = 2 * d - 1;
    float ri[RING], rq[RING], mi = 0, mq = 0;
    for (int k = 0; k < n; k++) mi += word_i(words[k]), mq += word_q(words[k]);
    mi /= n, mq /= n;
    const float step = -TWO_PI * offset_hz / (d * 1.0e6f), sr = cosf(step), si = sinf(step);
    float cr = 1, ci = 0;
    int count[2] = {0, 0};
    for (int k = 0; k < n; k++) {
        if ((k & 255) == 0) cr = cosf(step * k), ci = sinf(step * k); /* no drift */
        const float i = word_i(words[k]) - mi, q = scan_mirror ? mq - word_q(words[k]) : word_q(words[k]) - mq;
        ri[k % RING] = i * cr - q * ci;
        rq[k % RING] = i * ci + q * cr;
        const float t = cr * sr - ci * si;
        ci = cr * si + ci * sr;
        cr = t;
        const int base = k - (taps - 1);
        if (base < 0 || base % (d / 2)) continue;
        const int phase = base % d ? 1 : 0;
        float ai = 0, aq = 0;
        for (int j = 0; j < taps; j++) {
            const float w = j < d ? j + 1 : taps - j;
            ai += w * ri[(base + j) % RING];
            aq += w * rq[(base + j) % RING];
        }
        float *out = phase ? g_x1 : g_x0;
        out[2 * count[phase]] = ai / (d * d);
        out[2 * count[phase] + 1] = aq / (d * d);
        count[phase]++;
    }
    *n0 = count[0], *n1 = count[1];
}

/* |DFT|^2 of x at cyc cycles per sample. */
static float tone_power(const float *x, int n, float cyc)
{
    const float sr = cosf(TWO_PI * cyc), si = -sinf(TWO_PI * cyc);
    float cr = 1, ci = 0, re = 0, im = 0;
    for (int m = 0; m < n; m++) {
        re += x[2 * m] * cr - x[2 * m + 1] * ci;
        im += x[2 * m] * ci + x[2 * m + 1] * cr;
        const float t = cr * sr - ci * si;
        ci = cr * si + ci * sr;
        cr = t;
    }
    return re * re + im * im;
}

static float bin_power(int k)
{
    k &= NFFT_MAX - 1;
    return g_spec[2 * k] * g_spec[2 * k] + g_spec[2 * k + 1] * g_spec[2 * k + 1];
}

/* A spur lasts the whole burst and stands far above LTE: subtract up to 4 of them. */
static int remove_tones(float *x, int n)
{
    int removed = 0;
    for (; removed < 4; removed++) {
        memset(g_spec, 0, sizeof(float) * 2 * NFFT_MAX);
        memcpy(g_spec, x, sizeof(float) * 2 * n);
        fft(g_spec, NFFT_MAX);
        float mean = 0, best = 0;
        int at = 0;
        for (int k = 0; k < NFFT_MAX; k++) {
            const float p = bin_power(k);
            mean += p;
            if (p > best) best = p, at = k;
        }
        mean /= NFFT_MAX;
        if (best < 15.0f * mean) break;
        float cyc = (float)at / NFFT_MAX, width = 1.0f / NFFT_MAX;
        for (int it = 0; it < 10; it++) { /* halve the interval around the peak */
            width *= 0.5f;
            const float lo = tone_power(x, n, cyc - width), mid = tone_power(x, n, cyc),
                        hi = tone_power(x, n, cyc + width);
            if (lo > mid && lo > hi) cyc -= width;
            else if (hi > mid) cyc += width;
        }
        if (cyc > 0.5f) cyc -= 1.0f;
        float re = 0, im = 0;
        for (int m = 0; m < n; m++) {
            const float ph = TWO_PI * cyc * m, cs = cosf(ph), sn = sinf(ph);
            re += x[2 * m] * cs + x[2 * m + 1] * sn;
            im += x[2 * m + 1] * cs - x[2 * m] * sn;
        }
        re /= n, im /= n;
        for (int m = 0; m < n; m++) {
            const float ph = TWO_PI * cyc * m, cs = cosf(ph), sn = sinf(ph);
            x[2 * m] -= re * cs - im * sn;
            x[2 * m + 1] -= re * sn + im * cs;
        }
    }
    return removed;
}

#define COMBINE_PSS_MIN 0.28f
#define COMBINE_CAPTURES 5

struct root_best { float metric; struct pss_cand pss; int half; int window; };

/* The strongest refined PSS of a root in this window, at either decimation phase (chosen without the SSS). */
static void best_pss(const float *x0, int n0, const float *x1, int n1, const struct pss_cand *cand, int window,
                     struct root_best *b)
{
    for (int c = 0; c < 3 && cand[c].metric > 0; c++) {
        for (int half = 0; half < 2; half++) {
            struct pss_cand a = cand[c];
            pss_refine(half ? x1 : x0, half ? n1 : n0, &a);
            /* the SSS must be inside the window */
            if (a.metric > b->metric && a.pos >= 72) *b = (struct root_best){a.metric, a, half, window};
        }
    }
}

int scan_combined_cells(const struct scan_table *t, int nid2, struct scan_combined *out, int max)
{
    const int n = t->sum_n[nid2];
    if (n < COMBINE_CAPTURES) return 0;
    float floor = 0;
    for (int k = 0; k < 168; k++) floor += t->sum[nid2][k];
    floor /= 168.0f * n;
    int count = 0;
    bool used[168] = {0};
    while (count < max) {
        int best = -1;
        for (int k = 0; k < 168; k++)
            if (!used[k] && (best < 0 || t->sum[nid2][k] > t->sum[nid2][best])) best = k;
        const float score = t->sum[nid2][best] / n;
        /* Noise gives about "floor" on every group; a few captures spread it, so ask for more then. */
        if (score < floor * (2.0f + 6.0f / sqrtf((float)n))) break;
        /* SSS sequences share halves: a cell leaves ghosts near 1/4 of its score on other groups. */
        if (count && score < 0.6f * out[0].score) break;
        used[best] = true;
        out[count++] = (struct scan_combined){3 * best + nid2, n, score, floor};
    }
    return count;
}

static void keep(struct scan_table *t, const struct cs_ident *id, int sure, float level_db)
{
    struct scan_cell *c = NULL;
    for (int k = 0; k < t->n; k++)
        if (t->cell[k].pci == id->pci) c = &t->cell[k];
    if (!c) {
        if (t->n >= SCAN_MAX_CELLS) return;
        c = &t->cell[t->n++];
        memset(c, 0, sizeof(*c));
        c->pci = id->pci;
    }
    if (sure == 2) c->sure_hits++;
    else c->weak_hits++;
    if (id->sss.metric > c->sss) {
        c->sss = id->sss.metric;
        c->pss = id->pss.metric;
        c->cfo_hz = id->pss.cfo_hz;
        c->layout = id->sss.layout;
        c->level_db = level_db;
    }
}

static void search_window(const float *x0, int n0, const float *x1, int n1, struct scan_table *t, bool seen[504],
                          int window, struct root_best best[3])
{
    struct pss_hit h;
    PROF(PROF_PSS, pss_search(x0, n0, CS_SHIFTS_WIDE, &h));
    for (int r = 0; r < 3; r++)
        if (h.cand[r][0].metric > scan_best_pss[r])
            scan_best_pss[r] = h.cand[r][0].metric, scan_best_cfo[r] = h.cand[r][0].cfo_hz;
    for (int r = 0; r < 3; r++) {
        if (h.cand[r][0].metric >= COMBINE_PSS_MIN)
            PROF(PROF_PSS, best_pss(x0, n0, x1, n1, h.cand[r], window, &best[r]));
        if (h.cand[r][0].metric < CS_PSS_MIN) continue;
        struct cs_ident id;
        int sure;
        PROF(PROF_SSS, sure = cs_identify(x0, n0, x1, n1, h.cand[r], &id));
        if (id.sss.metric > scan_best_sss)
            scan_best_sss = id.sss.metric, scan_best_second = id.sss.second, scan_best_sss_pci = id.pci;
        if (!sure || id.pci < 0 || id.pci >= 504 || seen[id.pci]) continue; /* once per burst */
        seen[id.pci] = true;
        const float *x = id.half ? x1 : x0;
        float e = 0;
        for (int m = 0; m < CS_PSS_LEN; m++) {
            const float *s = x + 2 * (id.pss.pos + m);
            e += s[0] * s[0] + s[1] * s[1];
        }
        keep(t, &id, sure, 10.0f * log10f(id.pss.metric * e / CS_PSS_LEN / 262144.0f + 1e-12f));
    }
}

void scan_dsp_last(const float **x0, int *n0, const float **x1, int *n1)
{
    *x0 = g_x0, *x1 = g_x1, *n0 = g_n0, *n1 = g_n1;
}

int scan_dsp_burst(const uint32_t *words, int n, float offset_hz, struct scan_table *t)
{
    int n0, n1;
    PROF(PROF_MIX, mix_decimate(words, n, offset_hz, &n0, &n1));
    g_n0 = n0, g_n1 = n1;
    float pw = 0;
    for (int k = 0; k < 2 * n0; k++) pw += g_x0[k] * g_x0[k];
    scan_band_power += pw / n0;
    int spurs;
    PROF(PROF_SPUR, spurs = remove_tones(g_x0, n0); (void)remove_tones(g_x1, n1));
    bool seen[504] = {0};
    struct root_best best[3] = {{0}};
    /* pss_search takes 1024 samples: overlapping windows (PSS + SSS span 140). */
    const int last = n1 > 1024 ? n1 - 1024 : 0;
    const int starts[3] = {0, last < 780 ? last : 780, last};
    for (int w = 0; w < 3; w++) {
        if (w && starts[w] == starts[w - 1]) continue;
        const int s = starts[w];
        const int m0 = n0 - s > 1024 ? 1024 : n0 - s, m1 = n1 - s > 1024 ? 1024 : n1 - s;
        search_window(g_x0 + 2 * s, m0, g_x1 + 2 * s, m1, t, seen, s, best);
    }
    for (int r = 0; r < 3; r++) {
        if (best[r].metric <= 0) continue;
        if (best[r].metric > t->pss_metric[r]) {
            t->pss_metric[r] = best[r].metric;
            t->pss_us[r] = best[r].window + best[r].pss.pos; /* 1 MS/s: one sample per us */
        }
        const int s = best[r].window, half = best[r].half;
        const float *x = (half ? g_x1 : g_x0) + 2 * s;
        const int m = (half ? n1 : n0) - s > 1024 ? 1024 : (half ? n1 : n0) - s;
        float score[168];
        bool ok;
        PROF(PROF_SSS, ok = sss_scores(x, m, &best[r].pss, score));
        if (!ok) continue;
        for (int k = 0; k < 168; k++) t->sum[r][k] += score[k];
        t->sum_n[r]++;
    }
    return spurs;
}
