/* SPDX-License-Identifier: AGPL-3.0-or-later */
/*
 * PBCH (MIB), PCFICH, PDCCH (the SI-RNTI grant) and PDSCH (SIB1) of one FDD cell with a normal cyclic prefix,
 * 25/50/75/100 resource blocks, from 16380-sample bursts at 20 MS/s. The LO sits 1.5 MHz under the carrier, or on
 * it for 100 blocks (18 MHz of the 20 sampled). Delays are counted in "units" of 1/15.36 MHz whatever the width.
 * A burst is shorter than a subframe, so soft bits of several frames are combined.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "fastmath.h"
#include "sib.h"
#include "sib_tables.h"

#define PI_F 3.14159265359f
#define MAX_NFFT 2048
#define MAX_NSC 1200
#define TAPS 12           /* of the 20 -> 15.36 MS/s resampler */
#define MAX_PHASES 192
#define SLOT 7680         /* units */
#define EARLY 20          /* the FFT window starts this early inside the cyclic prefix */
#define NT 11             /* channel: delays -5..5 samples around the cell's timing */
#define CIR_FROM (-100)   /* timing search: delay of the cell in the FFT window */
#define CIR_LEN 201
#define JITTER 40         /* samples */
#define MAX_M 880         /* PDCCH resource element groups */
#define RANGE_BURSTS 45   /* without the MIB: try the next range of carrier offsets after this many */
static const float ranges[3] = {0, 10000.0f, -10000.0f}; /* their middles, Hz */
#define MAX_K 1056        /* turbo block: SIB1 up to 1032 bits */
#define TURBO_ITERS 8

typedef struct { float re, im; } cf;

static inline cf cadd(cf a, cf b) { return (cf){a.re + b.re, a.im + b.im}; }
static inline cf csub(cf a, cf b) { return (cf){a.re - b.re, a.im - b.im}; }
static inline cf cmul(cf a, cf b) { return (cf){a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
static inline cf cmulc(cf a, cf b) { return (cf){a.re * b.re + a.im * b.im, a.im * b.re - a.re * b.im}; } /* a b* */
static inline float cpow2(cf a) { return a.re * a.re + a.im * a.im; }

/* Kept between bursts */
struct state {
    int pci;
    int64_t ref_us;      /* (call - offset) of the first burst: the 5 ms grid */
    int have_ref, parity; /* half frames from ref_us with this parity are subframe 0; -1 unknown */
    float cir[CIR_LEN];
    int alternate;
    int lag;             /* where the cell sits, samples after nominal */
    int shift_us;        /* correction of the caller's grid for clock drift */
    float ref_signal, ref_noise; /* port 0 of the last channel(): raw powers per resource element */
    cf cp;               /* cyclic prefix correlation, summed over the bursts: its angle is the offset */
    int range, in_range; /* which of ranges[] is being tried, bursts spent there without the MIB */
    float near_hz;       /* the offset is taken nearest to this */
    double carrier_hz;   /* 0: unknown, no drift to follow */
    int64_t phase_time_us;
    int coarse;          /* where this burst's prefixes put the symbols, units after nominal */
    int have_coarse;
    /* MIB */
    int mib;             /* 1 when decoded */
    int64_t mib_half;    /* half frame index of the sf0 the SFN belongs to */
    float (*pbch[3])[480]; /* per port hypothesis (1, 2, 4), per frame mod 4: descrambled on use */
    /* SIB1 */
    float *soft[3];      /* MAX_K + 4 each: systematic and the two parities */
    int k;               /* turbo block size of soft[], 0: empty */
    struct sib_info info;
    float (*taps)[TAPS]; /* "phases" of them */
    cf *tw;              /* nfft: exp(-2 pi i n / nfft) */
    float *eq;           /* per |subcarrier|: undoes the resampler's droop */
    int nfft, scale, phases; /* 1024, 1, 96; 2048, 2, 192 for 100 blocks */
    float mix_hz;    cf mix[40];          /* exp(-2 pi i 3 n / 40): -1.5 MHz at 20 MS/s */
};

/* Scratch of one call */
union work {
    struct {
        cf fft[MAX_NFFT];
        cf y[MAX_NSC];
        float z[MAX_M * 8];
        int16_t perm[MAX_M + 32];
    } rf;
    struct {
        float alpha[MAX_K + 4][8];
        float sys[MAX_K + 4], par[MAX_K + 4], sysi[MAX_K], apri[MAX_K], ext[MAX_K], out[MAX_K];
        uint16_t qpp[MAX_K];
    } turbo;
};
_Static_assert(sizeof(union work) <= 65536, "the decoder's scratch fits 64 KB");

/* With ESPHome's psram: component, malloc() only gives internal RAM, of which little is left: ask for PSRAM,
 * and take internal RAM only without it. */
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static void *get_memory(size_t bytes)
{
    return heap_caps_malloc_prefer(bytes, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
}
#else
static void *get_memory(size_t bytes) { return malloc(bytes); }
#endif

static struct state *S;
static union work *W;
static cf g_avg[4][NT]; /* this burst's channel, per port: delay taps */

const struct sib_info *sib_get(void) { return S ? &S->info : NULL; }

#define PBCH_BYTES (4 * 480 * sizeof(float))
#define SOFT_BYTES ((MAX_K + 4) * sizeof(float))

static void clear_pbch(void)
{
    for (int i = 0; i < 3; i++) memset(S->pbch[i], 0, PBCH_BYTES);
}
static void clear_soft(void)
{
    for (int i = 0; i < 3; i++) memset(S->soft[i], 0, SOFT_BYTES);
}

/* What is kept between bursts, about 50 KB, in pieces of 8 KB at most: the heap has no large hole left. */
static struct state *allocate(void)
{
    static struct state st;
    static bool ok;
    if (ok) return &st;
    void **piece[] = {(void **)&st.pbch[0], (void **)&st.pbch[1], (void **)&st.pbch[2], (void **)&st.soft[0],
                      (void **)&st.soft[1], (void **)&st.soft[2], (void **)&st.taps, (void **)&st.tw, (void **)&st.eq};
    const size_t bytes[] = {PBCH_BYTES, PBCH_BYTES, PBCH_BYTES, SOFT_BYTES,
                            SOFT_BYTES, SOFT_BYTES, MAX_PHASES * sizeof(*st.taps),
                            MAX_NFFT * sizeof(cf), (MAX_NSC / 2 + 1) * sizeof(float)};
    ok = true;
    for (int i = 0; i < 9; i++) {
        if (!*piece[i]) *piece[i] = get_memory(bytes[i]); /* what was had stays for the next try */
        if (!*piece[i]) ok = false;
    }
    return ok ? &st : NULL;
}

int sib_begin(int pci, int nrb, void *work)
{
    S = allocate();
    if (!S || !work) return -1;
    W = work;
    const struct state old = *S;
    memset(S, 0, sizeof(*S));
    memcpy(S->pbch, old.pbch, sizeof(S->pbch));
    memcpy(S->soft, old.soft, sizeof(S->soft));
    S->taps = old.taps, S->tw = old.tw, S->eq = old.eq;
    clear_pbch();
    clear_soft();
    S->pci = pci;
    S->parity = -1;
    S->info.nrb = nrb;
    const bool wide = nrb == 100;
    S->scale = wide ? 2 : 1;
    S->nfft = 1024 * S->scale;
    S->phases = 96 * S->scale;
    for (int n = 0; n < S->nfft; n++)
        S->tw[n] = (cf){cosf(2 * PI_F * n / S->nfft), -sinf(2 * PI_F * n / S->nfft)};
    /* the carrier sits 1.5 MHz above the LO (3 cycles in 40 samples), or on it */
    for (int n = 0; n < 40; n++)
        S->mix[n] = wide ? (cf){1, 0} : (cf){cosf(2 * PI_F * 3 * n / 40), -sinf(2 * PI_F * 3 * n / 40)};
    /* windowed sinc, cut at 7.4 MHz, or at the input's Nyquist frequency when 9 MHz must pass */
    const float cut = wide ? 0.5f : 0.37f;
    for (int p = 0; p < S->phases; p++) {
        float sum = 0;
        for (int k = 0; k < TAPS; k++) {
            const float t = (float)(k - TAPS / 2 + 1) - (float)p / S->phases, x = 2 * PI_F * cut * t;
            const float u = 2 * PI_F * (t + TAPS / 2) / TAPS;
            const float win = 0.42f - 0.5f * cosf(u) + 0.08f * cosf(2 * u);
            S->taps[p][k] = (fabsf(t) < 1e-4f ? 1.0f : sinf(x) / x) * win;
            sum += S->taps[p][k];
        }
        for (int k = 0; k < TAPS; k++) S->taps[p][k] /= sum;
    }
    for (int f = 0; f <= MAX_NSC / 2; f++) S->eq[f] = 1;
    if (wide) {
        /* the filter's response at each subcarrier, from a quarter of its phases */
        for (int f = 0; f <= MAX_NSC / 2; f++) {
            const float w = 2 * PI_F * f * 15000.0f / 20.0e6f;
            const cf step = {cosf(w), sinf(w)};
            float sum = 0;
            for (int p = 0; p < S->phases; p += 4) {
                const float a0 = w * ((float)(1 - TAPS / 2) - (float)p / S->phases);
                cf r = {cosf(a0), sinf(a0)};
                for (int k = 0; k < TAPS; k++) sum += S->taps[p][k] * r.re, r = cmul(r, step);
            }
            const float gain = sum / (S->phases / 4);
            S->eq[f] = 1.0f / (gain > 0.2f ? gain : 0.2f);
        }
    }
    return 0;
}

/* The burst and its OFDM symbols */

struct burst {
    const uint32_t *w;
    int n;
    float mean_i, mean_q;
    int s0;     /* subframe start, samples at 15.36 MS/s from the burst's first one */
    int sf;     /* 0 or 5 */
    int have;   /* the symbol W->rf.y holds, -1: none */
};

static void fft(cf *d)
{
    const int n = S->nfft;
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            const cf t = d[i];
            d[i] = d[j], d[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int half = len / 2, step = n / len;
        for (int i = 0; i < n; i += len) {
            for (int k = 0; k < half; k++) {
                const cf t = cmul(d[i + half + k], S->tw[k * step]);
                d[i + half + k] = csub(d[i + k], t);
                d[i + k] = cadd(d[i + k], t);
            }
        }
    }
}

/* Where symbol s (0..13) of the subframe has its useful part, from the subframe's start, in units. */
static int symbol_at(int s)
{
    const int l = s % 7;
    return s / 7 * SLOT + (l ? 1104 + 1096 * (l - 1) + 72 : 80);
}

static int nsc(void) { return S->info.nrb * 12; }
static int kidx(int i) { return i - nsc() / 2 + (i >= nsc() / 2); } /* subcarrier i to its frequency index */

/* The phase of subcarrier k for a delay of d units. */
static inline cf twiddle(int k, int d) { return S->tw[(k * d * S->scale) & (S->nfft - 1)]; }

/* The carrier offset (the board's crystal against the network's clock) and where the symbols are.
 * A cyclic prefix repeats the end of its
 * symbol 1/15 kHz later, turned by the offset: no ambiguity up to 7.5 kHz. The pilots alone, 4 symbols apart,
 * only reach 1.7 kHz. Every position of the slot is tried, and the best one says when the symbols start: a
 * capture can begin tens of microseconds late, while the pilots' echo only places a cell within 11 us (they
 * are 6 subcarriers apart) and is searched over +-6.5 us. */
#define CP_LAG 1333      /* and a third: 1024 samples at 15.36 MS/s, at 20 */
#define CP_BINS 2500     /* a slot, in bins of 4 samples at 20 MS/s */
#define CP_WIDTH 23      /* bins: the shortest prefix */
#define CP_MIN_RHO 0.3f  /* under this, the burst says nothing */

static cf mixed(const struct burst *b, int m)
{
    const cf v = {(float)((int32_t)(b->w[m] << 22) >> 22) - b->mean_i,
                  b->mean_q - (float)((int32_t)(b->w[m] << 12) >> 22)};
    return cmul(v, S->mix[m % 40]);
}

/* -1: the burst shows no prefixes. Else the bin of a slot's start. */
static int track_offset(const struct burst *b)
{
    static const int prefix[7] = {0, 360, 717, 1074, 1431, 1788, 2145}; /* bins from the slot's start */
    cf *sum = (cf *)W; /* scratch of this call, free before the first symbol */
    float *energy = (float *)(sum + CP_BINS);
    memset(sum, 0, CP_BINS * sizeof(*sum));
    memset(energy, 0, CP_BINS * sizeof(*energy));
    for (int m = 0; m + CP_LAG + 1 < b->n; m++) {
        const cf x = mixed(b, m), a = mixed(b, m + CP_LAG), c = mixed(b, m + CP_LAG + 1);
        const cf late = {(2 * a.re + c.re) / 3, (2 * a.im + c.im) / 3};
        const int bin = m / 4 % CP_BINS;
        sum[bin] = cadd(sum[bin], cmulc(x, late));
        energy[bin] += 0.5f * (cpow2(x) + cpow2(late));
    }
    /* A steady line (spur) repeats itself at any lag: its correlation is the same all over the slot, unlike a
     * prefix's. Take that constant part away, or a strong line sets the offset. */
    cf mean = {0, 0};
    for (int bin = 0; bin < CP_BINS; bin++) mean = cadd(mean, sum[bin]);
    mean = (cf){mean.re / CP_BINS, mean.im / CP_BINS};
    for (int bin = 0; bin < CP_BINS; bin++) sum[bin] = (cf){sum[bin].re - mean.re, sum[bin].im - mean.im};
    cf best = {0, 0};
    float best_power = 0, best_energy = 1;
    int best_at = 0;
    for (int at = 0; at < CP_BINS; at++) {
        cf c = {0, 0};
        float e = 0;
        for (int l = 0; l < 7; l++)
            for (int k = 0; k < CP_WIDTH; k++) {
                const int bin = (at + prefix[l] + k) % CP_BINS;
                c = cadd(c, sum[bin]), e += energy[bin];
            }
        if (cpow2(c) > best_power) best_power = cpow2(c), best = c, best_energy = e, best_at = at;
    }
    const float rho = sqrtf(best_power) / (best_energy + 1e-9f);
    if (rho < CP_MIN_RHO) return -1;
    const float unit = rho / (sqrtf(best_power) + 1e-9f);
    S->cp = (cf){0.8f * S->cp.re + unit * best.re, 0.8f * S->cp.im + unit * best.im};
    /* The angle only gives the offset modulo the 15 kHz subcarrier spacing. */
    const float cfo = -atan2f(S->cp.im, S->cp.re) * 15000.0f / (2 * PI_F);
    S->info.cfo_hz = cfo + 15000.0f * floorf((S->near_hz - cfo) / 15000.0f + 0.5f);
    return best_at;
}

#define SYMBOL_UNITS 1097 /* mean OFDM symbol, prefix included */

/* The delay after "nominal" that the slot found by track_offset() gives, within half a symbol. */
static int coarse_delay(int bin, int nominal)
{
    if (bin < 0) return 0;
    int d = (bin * 4 * 96 / 125 - nominal + EARLY) % SLOT;
    if (d < 0) d += SLOT;
    if (d > SLOT / 2) d -= SLOT;
    const int symbols = (d + (d >= 0 ? SYMBOL_UNITS / 2 : -SYMBOL_UNITS / 2)) / SYMBOL_UNITS;
    return d - symbols * SYMBOL_UNITS;
}

/* The used subcarriers of symbol s into y; false if the burst does not hold it. */
static bool symbol(struct burst *b, int s, cf *y)
{
    const int st = (b->s0 + symbol_at(s) - EARLY) * S->scale, phases = S->phases;
    const long first = (long)st * 125, last = (long)(st + S->nfft - 1) * 125;
    if (first < -24L * phases || last / phases + TAPS / 2 > b->n + 24) return false;
    if (b->have == s) return true; /* the ports share their pilot symbols */
    cf *x = W->rf.fft;
    /* undo the carrier offset, in phase from one symbol of the burst to the next */
    const float turn = -2 * PI_F * S->info.cfo_hz / (15.36e6f * S->scale);
    const cf step = {cosf(turn), sinf(turn)};
    cf rot = {cosf(turn * st), sinf(turn * st)};
    for (int n = 0; n < S->nfft; n++) {
        const long pos = (long)(st + n) * 125;
        long i0 = pos / phases;
        int ph = (int)(pos - i0 * phases);
        if (ph < 0) ph += phases, i0--;
        cf sum = {0, 0};
        for (int k = 0; k < TAPS; k++) {
            const long m = i0 + k - TAPS / 2 + 1;
            if (m < 0 || m >= b->n) continue;
            /* conjugated: the S31's spectrum is mirrored */
            const cf v = {(float)((int32_t)(b->w[m] << 22) >> 22) - b->mean_i,
                          b->mean_q - (float)((int32_t)(b->w[m] << 12) >> 22)};
            const cf r = cmul(v, S->mix[m % 40]);
            sum.re += S->taps[ph][k] * r.re, sum.im += S->taps[ph][k] * r.im;
        }
        x[n] = cmul(sum, rot);
        rot = cmul(rot, step);
    }
    fft(x);
    for (int i = 0; i < nsc(); i++) {
        const int k = kidx(i);
        const float g = S->eq[k < 0 ? -k : k];
        const cf v = x[k & (S->nfft - 1)];
        y[i] = (cf){v.re * g, v.im * g};
    }
    b->have = s;
    return true;
}

/* Sequences (36.211 7.2) */

struct gold { uint32_t x1, x2; };

static inline unsigned gold_bit(struct gold *g)
{
    const unsigned out = (g->x1 ^ g->x2) & 1;
    g->x1 = g->x1 >> 1 | (((g->x1 >> 3 ^ g->x1) & 1) << 30);
    g->x2 = g->x2 >> 1 | (((g->x2 >> 3 ^ g->x2 >> 2 ^ g->x2 >> 1 ^ g->x2) & 1) << 30);
    return out;
}
static void gold_init(struct gold *g, uint32_t cinit)
{
    g->x1 = 1, g->x2 = cinit;
    for (int i = 0; i < 1600; i++) (void)gold_bit(g);
}

/* Cell reference signals */

/* The least squares estimate of port's channel in symbol s: NT delay taps g, the residual power, and into
 * pil[] the raw pilot estimates. False if the burst does not hold the symbol. */
struct pilots {
    cf h[2 * 100];
    int v; /* first pilot subcarrier */
    int n;
};

static bool pilots_of(struct burst *b, int s, int port, int sf, struct pilots *p)
{
    cf *y = W->rf.y;
    if (!symbol(b, s, y)) return false;
    const int slot = 2 * sf + s / 7, l = s % 7, pci = S->pci;
    int v;
    if (port < 2) v = (port == 0) == (l == 0) ? 0 : 3;
    else v = (3 * (port - 2) + 3 * (slot % 2)) % 6;
    p->v = (v + pci % 6) % 6;
    p->n = 2 * S->info.nrb;
    struct gold g;
    gold_init(&g, 1024u * (7 * (slot + 1) + l + 1) * (2 * pci + 1) + 2 * pci + 1);
    for (int i = 0; i < 2 * (110 - S->info.nrb); i++) (void)gold_bit(&g);
    for (int m = 0; m < p->n; m++) {
        const float a = gold_bit(&g) ? -0.70710678f : 0.70710678f;
        const float c = gold_bit(&g) ? -0.70710678f : 0.70710678f;
        p->h[m] = cmulc(y[p->v + 6 * m], (cf){a, c});
    }
    return true;
}

static float fit(const struct pilots *p, cf g[NT])
{
    cf a[NT][NT] = {0}, rhs[NT] = {0};
    for (int m = 0; m < p->n; m++) {
        const int k = kidx(p->v + 6 * m);
        cf e[NT];
        for (int t = 0; t < NT; t++) e[t] = twiddle(k, t - NT / 2 + EARLY);
        for (int r = 0; r < NT; r++) {
            rhs[r] = cadd(rhs[r], cmulc(p->h[m], e[r]));
            for (int c = 0; c <= r; c++) a[r][c] = cadd(a[r][c], cmulc(e[c], e[r]));
        }
    }
    for (int r = 0; r < NT; r++) a[r][r].re += 2.0f;
    for (int c = 0; c < NT; c++) { /* Cholesky */
        float d = a[c][c].re;
        for (int k = 0; k < c; k++) d -= cpow2(a[c][k]);
        d = sqrtf(d > 1e-6f ? d : 1e-6f);
        a[c][c] = (cf){d, 0};
        for (int r = c + 1; r < NT; r++) {
            cf v = a[r][c];
            for (int k = 0; k < c; k++) v = csub(v, cmulc(a[r][k], a[c][k]));
            a[r][c] = (cf){v.re / d, v.im / d};
        }
    }
    for (int r = 0; r < NT; r++) {
        for (int k = 0; k < r; k++) rhs[r] = csub(rhs[r], cmul(a[r][k], rhs[k]));
        rhs[r] = (cf){rhs[r].re / a[r][r].re, rhs[r].im / a[r][r].re};
    }
    for (int r = NT - 1; r >= 0; r--) {
        cf v = rhs[r];
        for (int k = r + 1; k < NT; k++) v = csub(v, cmul((cf){a[k][r].re, -a[k][r].im}, g[k]));
        g[r] = (cf){v.re / a[r][r].re, v.im / a[r][r].re};
    }
    float res = 0;
    for (int m = 0; m < p->n; m++) {
        const int k = kidx(p->v + 6 * m);
        cf h = {0, 0};
        for (int t = 0; t < NT; t++) h = cadd(h, cmul(g[t], twiddle(k, t - NT / 2 + EARLY)));
        res += cpow2(csub(p->h[m], h));
    }
    return res / p->n;
}

/* The pilot symbols of ports 0/1 in a subframe. */
static const int crs01[4] = {0, 4, 7, 11};

/* The cell's delay in this burst, from the echo of its pilots under the subframe number sf. Returns the peak
 * over the mean (how sure), the delay in *delay and the profile in prof. */
static float timing(struct burst *b, int sf, float *prof, int *delay)
{
    memset(prof, 0, CIR_LEN * sizeof(float));
    struct pilots p;
    int used = 0;
    for (int i = 0; i < 4; i++) {
        for (int port = 0; port < 2; port++) {
            if (!pilots_of(b, crs01[i], port, sf, &p)) continue;
            used++;
            float e = 1e-9f;
            for (int m = 0; m < p.n; m++) e += cpow2(p.h[m]);
            for (int d = 0; d < CIR_LEN; d++) {
                cf sum = {0, 0};
                for (int m = 0; m < p.n; m++)
                    sum = cadd(sum, cmulc(p.h[m], twiddle(kidx(p.v + 6 * m), d + CIR_FROM)));
                prof[d] += cpow2(sum) / e;
            }
        }
    }
    float best = 0, mean = 0;
    for (int d = 0; d < CIR_LEN; d++) {
        mean += prof[d] / CIR_LEN;
        if (prof[d] > best) best = prof[d], *delay = d + CIR_FROM;
    }
    return used ? best / (mean + 1e-9f) : 0;
}

/* The four ports' channel over all subcarriers, averaged over the pilot symbols in view, with the phase ramp
 * of the leftover frequency offset (radians per symbol) and the noise power per port. */
static bool channel(struct burst *b, float nv[4], float *slope)
{
    cf g[4][4][NT];
    int at[4][4], count[4] = {0};
    struct pilots p;
    float num = 0, den = 0, raw = 0, res = 0;
    static const int all[6] = {0, 1, 4, 7, 8, 11};
    for (int port = 0; port < 4; port++) nv[port] = 0;
    for (int i = 0; i < 6; i++) {
        const bool of23 = all[i] == 1 || all[i] == 8;
        for (int port = of23 ? 2 : 0; port < (of23 ? 4 : 2); port++) {
            if (!pilots_of(b, all[i], port, b->sf, &p)) continue;
            const int c = count[port]++;
            at[port][c] = all[i];
            const float left = fit(&p, g[port][c]);
            nv[port] += left;
            if (!port) {
                /* what the fit's few delays cannot explain is noise; they absorb NT / n of it themselves */
                float power = 0;
                for (int m = 0; m < p.n; m++) power += cpow2(p.h[m]) / p.n;
                raw += power, res += left * p.n / (p.n - NT);
            }
            if (!c) continue;
            cf dot = {0, 0};
            for (int t = 0; t < NT; t++) dot = cadd(dot, cmulc(g[port][c][t], g[port][0][t]));
            const float dt = (float)(all[i] - at[port][0]), ang = atan2f(dot.im, dot.re);
            const float w = sqrtf(cpow2(dot)); /* weak estimates say little about the phase */
            num += w * dt * ang, den += w * dt * dt;
        }
    }
    for (int port = 0; port < 4; port++) {
        if (!count[port]) {
            if (port < 2) return false;
            nv[port] = -1;
        } else nv[port] /= count[port];
    }
    *slope = den > 0 ? num / den : 0;
    S->ref_noise = res / count[0];
    S->ref_signal = raw / count[0] - S->ref_noise;
    for (int port = 0; port < 4; port++) {
        cf avg[NT] = {0};
        for (int c = 0; c < count[port]; c++) {
            const float a = -*slope * at[port][c];
            const cf r = {cosf(a), sinf(a)};
            for (int t = 0; t < NT; t++) avg[t] = cadd(avg[t], cmul(g[port][c][t], r));
        }
        const float inv = count[port] ? 1.0f / count[port] : 0;
        for (int t = 0; t < NT; t++) g_avg[port][t] = (cf){avg[t].re * inv, avg[t].im * inv};
    }
    return true;
}

/* A port's channel on subcarrier i: worked out where needed, a table of them all would not fit. */
static cf chan(int port, int i)
{
    const int k = kidx(i);
    cf h = {0, 0};
    for (int t = 0; t < NT; t++) h = cadd(h, cmul(g_avg[port][t], twiddle(k, t - NT / 2 + EARLY)));
    return h;
}

/* Undo transmit diversity for n resource elements (1, 2 or 4 by the port count) of symbol s: soft bits
 * (positive: 0), I then Q per symbol. */
static void demap(const int *re, int ports, int s, float slope, float nv, float *out)
{
    const cf rot = {cosf(slope * s), sinf(slope * s)};
    const cf *y = W->rf.y;
    cf x[4];
    if (ports == 1) {
        x[0] = cmulc(y[re[0]], cmul(chan(0, re[0]), rot));
    } else {
        for (int pair = 0; pair < (ports == 4 ? 2 : 1); pair++) {
            const int a = pair, c = ports == 4 ? 2 + pair : 1, o = 2 * pair;
            const cf ha = cmul(chan(a, re[o]), rot), hb = cmul(chan(c, re[o + 1]), rot);
            const cf r0 = y[re[o]], r1 = y[re[o + 1]];
            x[o] = cadd(cmulc(r0, ha), cmulc(hb, r1));
            x[o + 1] = csub(cmulc(r1, ha), cmulc(hb, r0));
        }
    }
    for (int i = 0; i < ports; i++) out[2 * i] = x[i].re / nv, out[2 * i + 1] = x[i].im / nv;
}

static float noise(const float nv[4], int ports)
{
    float v = 0;
    for (int p = 0; p < ports; p++) v += nv[p] > 0 ? nv[p] : nv[0];
    return v / ports + 1e-9f;
}

/* Channel coding */

static uint32_t crc_bits(const uint8_t *bits, int n, uint32_t poly, int len)
{
    uint32_t reg = 0;
    for (int i = 0; i < n; i++) {
        const unsigned fb = ((reg >> (len - 1)) & 1) ^ bits[i];
        reg = (reg << 1) & ((1u << len) - 1);
        if (fb) reg ^= poly;
    }
    return reg;
}

static uint32_t bits_value(const uint8_t *bits, int n)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v = v << 1 | bits[i];
    return v;
}

static const uint8_t conv_columns[32] = {1, 17, 9,  25, 5, 21, 13, 29, 3, 19, 11, 27, 7, 23, 15, 31,
                                         0, 16, 8,  24, 4, 20, 12, 28, 2, 18, 10, 26, 6, 22, 14, 30};

/* The sub-block interleaver of the convolutional code over d entries: order[j] = input index. */
static void conv_order(int d, int16_t *order)
{
    const int rows = (d + 31) / 32, nd = 32 * rows - d;
    int j = 0;
    for (int c = 0; c < 32; c++)
        for (int r = 0; r < rows; r++) {
            const int i = r * 32 + conv_columns[c] - nd;
            if (i >= 0) order[j++] = (int16_t)i;
        }
}

/* Soft bits of a rate matched convolutional code (e of them, repetition) into llr[3 * d]. */
static void conv_dematch(const float *e, int n, int d, float *llr)
{
    int16_t order[64];
    conv_order(d, order);
    memset(llr, 0, 3 * d * sizeof(float));
    for (int j = 0; j < n; j++) {
        const int k = j % (3 * d);
        llr[(k / d) * d + order[k % d]] += e[j];
    }
}

#define CONV_D 44         /* a 28 bit grant and its CRC */

/* Tail-biting Viterbi decoder (K = 7, 133 171 165): three turns, the middle one kept. */
static void viterbi(const float *llr, int d, uint8_t *bits)
{
    static const uint8_t poly[3] = {0133, 0171, 0165};
    float pm[64] = {0}, next[64];
    static uint64_t back[3 * CONV_D];
    uint8_t out[128]; /* coded bits of register (input << 6 | state) */
    for (int r = 0; r < 128; r++) {
        out[r] = 0;
        for (int p = 0; p < 3; p++) out[r] |= (__builtin_popcount(r & poly[p]) & 1) << p;
    }
    for (int t = 0; t < 3 * d; t++) {
        float bm[8], top = -1e30f;
        for (int c = 0; c < 8; c++) {
            bm[c] = 0;
            for (int p = 0; p < 3; p++) bm[c] += (c >> p & 1) ? -llr[p * d + t % d] : llr[p * d + t % d];
        }
        uint64_t dec = 0;
        for (int ns = 0; ns < 64; ns++) { /* ns = (b << 5 | state >> 1) */
            const int b = ns >> 5, s0 = (ns << 1) & 63, s1 = s0 | 1;
            const float m0 = pm[s0] + bm[out[b << 6 | s0]], m1 = pm[s1] + bm[out[b << 6 | s1]];
            next[ns] = m1 > m0 ? m1 : m0;
            if (m1 > m0) dec |= 1ull << ns;
            if (next[ns] > top) top = next[ns];
        }
        back[t] = dec;
        for (int s = 0; s < 64; s++) pm[s] = next[s] - top;
    }
    int s = 0;
    for (int i = 1; i < 64; i++)
        if (pm[i] > pm[s]) s = i;
    for (int t = 3 * d - 1; t >= 0; t--) {
        if (t >= d && t < 2 * d) bits[t - d] = (uint8_t)(s >> 5);
        s = ((s << 1) & 63) | (int)(back[t] >> s & 1);
    }
}

/* MIB */

#define CENTRE 72

/* The 480 soft bits of this frame's PBCH under a port count; false if the channel is unknown. */
static void pbch_soft(struct burst *b, int ports, float nv, float slope, float *soft)
{
    const int c0 = nsc() / 2 - CENTRE / 2;
    int n = 0;
    for (int l = 0; l < 4; l++) {
        const bool here = symbol(b, 7 + l, W->rf.y);
        int re[4], m = 0;
        for (int k = 0; k < CENTRE; k++) {
            if (l < 2 && (c0 + k) % 3 == S->pci % 3) continue;
            re[m++] = c0 + k;
            if (m < ports) continue;
            if (here) demap(re, ports, 7 + l, slope, nv, soft + n);
            else memset(soft + n, 0, 2 * ports * sizeof(float));
            n += 2 * ports;
            m = 0;
        }
    }
}

static bool mib_try(const float *soft480[4], int phase, int ports, int frame_mod4, int64_t half)
{
    float llr[120] = {0};
    int16_t order[64];
    conv_order(40, order);
    struct gold g;
    gold_init(&g, S->pci);
    for (int q = 0; q < 4; q++) {
        const float *s = soft480[(q - phase) & 3];
        for (int i = 0; i < 480; i++) {
            const float v = gold_bit(&g) ? -1.0f : 1.0f;
            if (!s) continue;
            const int k = (q * 480 + i) % 120;
            llr[(k / 40) * 40 + order[k % 40]] += v * s[i];
        }
    }
    uint8_t bits[40];
    viterbi(llr, 40, bits);
    const uint32_t mask = ports == 1 ? 0 : ports == 2 ? 0xffff : 0x5555;
    if ((crc_bits(bits, 24, 0x1021, 16) ^ mask) != bits_value(bits + 24, 16)) return false;
    static const int bw[8] = {6, 15, 25, 50, 75, 100, 0, 0};
    const int nrb = bw[bits_value(bits, 3)];
    if (nrb != S->info.nrb || bits_value(bits + 14, 10) != 0) return false; /* spare bits are zero */
    S->info.ports = ports;
    S->info.phich_ext = bits[3];
    S->info.phich_res = (int)bits_value(bits + 4, 2);
    S->info.sfn = (int)bits_value(bits + 6, 8) * 4 + ((frame_mod4 + phase) & 3);
    S->mib_half = half;
    S->mib = 1;
    return true;
}

static enum sib_event mib_feed(struct burst *b, int64_t half)
{
    float nv[4], slope;
    if (!channel(b, nv, &slope)) return SIB_NOTHING;
    S->info.sf0_captures++;
    const int frame = (int)((half - S->parity) / 2), mod4 = frame & 3;
    static float soft[480];
    for (int hyp = 2; hyp >= 0; hyp--) {
        const int ports = 1 << hyp;
        pbch_soft(b, ports, noise(nv, ports), slope, soft);
        const float *one[4] = {soft, NULL, NULL, NULL};
        for (int q = 0; q < 4; q++) /* this frame alone, as each quarter of the 40 ms */
            if (mib_try(one, q, ports, 0, half)) return SIB_GOT_MIB;
        for (int i = 0; i < 480; i++) S->pbch[hyp][mod4][i] += soft[i];
        if (S->info.sf0_captures < 2) continue;
        const float *all[4];
        for (int q = 0; q < 4; q++) all[q] = S->pbch[hyp][q];
        for (int ph = 0; ph < 4; ph++)
            if (mib_try(all, ph, ports, mod4, half)) return SIB_GOT_MIB;
    }
    return SIB_NOTHING;
}

/* PDCCH */

static bool reg_start(int i, int l, int ports, int *len)
{
    *len = l == 0 || (l == 1 && ports == 4) ? 6 : 4;
    return (i % 12) % *len == 0;
}

/* The resource elements of the group at subcarrier i of symbol l: 4 of them. */
static void reg_res(int i, int len, int re[4])
{
    int m = 0;
    for (int j = 0; j < len && m < 4; j++)
        if (len == 4 || (i + j) % 3 != S->pci % 3) re[m++] = i + j;
}

static void reg_soft(const int re[4], int s, float slope, float nv, float out[8])
{
    const int ports = S->info.ports;
    for (int i = 0; i < 4; i += ports) demap(re + i, ports, s, slope, nv, out + 2 * i);
}

static int phich_groups(void)
{
    static const int num[4] = {1, 1, 1, 2}, den[4] = {6, 2, 1, 1};
    const int r = S->info.phich_res, d = den[r] * 8;
    return (num[r] * S->info.nrb + d - 1) / d;
}

/* Which of symbol 0's groups carry PCFICH or PHICH. */
static void control_taken(uint8_t taken[MAX_NSC])
{
    const int n = nsc(), nrb = S->info.nrb, pci = S->pci;
    memset(taken, 0, MAX_NSC);
    for (int i = 0; i < 4; i++) taken[(6 * (pci % (2 * nrb)) + i * nrb / 2 * 6) % n] = 1;
    static int16_t free_at[2 * 100];
    int n0 = 0;
    for (int i = 0; i < n; i += 6)
        if (!taken[i]) free_at[n0++] = (int16_t)i;
    for (int m = 0; m < phich_groups(); m++)
        for (int j = 0; j < 3; j++) taken[free_at[(pci + m + j * n0 / 3) % n0]] = 1;
}

/* The control region's soft bits: deinterleaved PDCCH quadruplets into z. Returns the CCEs, 0: not possible. */
static int pdcch(struct burst *b, float slope, float nv, int *cfi_out)
{
    const int n = nsc(), pci = S->pci, ports = S->info.ports;
    cf *y = W->rf.y;
    if (!symbol(b, 0, y)) return 0;
    float cf_soft[32], score[3] = {0};
    for (int i = 0; i < 4; i++) {
        int re[4];
        reg_res((6 * (pci % (2 * S->info.nrb)) + i * S->info.nrb / 2 * 6) % n, 6, re);
        reg_soft(re, 0, slope, nv, cf_soft + 8 * i);
    }
    struct gold g;
    gold_init(&g, (uint32_t)(b->sf + 1) * (2 * pci + 1) * 512 + pci);
    for (int i = 0; i < 32; i++) {
        const float v = gold_bit(&g) ? -cf_soft[i] : cf_soft[i];
        for (int c = 0; c < 3; c++) score[c] += i % 3 == c ? v : -v; /* codewords 011.. 101.. 110.. */
    }
    int cfi = 1;
    for (int c = 1; c < 3; c++)
        if (score[c] > score[cfi - 1]) cfi = c + 1;
    *cfi_out = cfi;

    static uint8_t taken[MAX_NSC];
    control_taken(taken);
    int m = 0, len;
    for (int i = 0; i < n; i++)
        for (int l = 0; l < cfi; l++)
            if (reg_start(i, l, ports, &len) && !(l == 0 && taken[i])) m++;
    if (m > MAX_M) return 0;
    int16_t *order = W->rf.perm;
    conv_order(m, order);
    for (int want = 0; want < cfi; want++) {
        if (!symbol(b, want, y)) return 0;
        int q = 0;
        for (int i = 0; i < n; i++)
            for (int l = 0; l < cfi; l++) {
                if (!reg_start(i, l, ports, &len) || (l == 0 && taken[i])) continue;
                if (l == want) {
                    int re[4];
                    reg_res(i, len, re);
                    reg_soft(re, l, slope, nv, W->rf.z + 8 * order[(q + pci) % m]);
                }
                q++;
            }
    }
    const int cce = m / 9;
    gold_init(&g, (uint32_t)b->sf * 512 + pci);
    for (int i = 0; i < cce * 72; i++)
        if (gold_bit(&g)) W->rf.z[i] = -W->rf.z[i];
    return cce;
}

/* Distributed allocations (36.211 6.2.3.2): the gap, and how many virtual blocks there are. */
static int gap_of(int nrb, int gap2)
{
    return nrb == 100 ? (gap2 ? 16 : 48) : nrb == 75 ? (gap2 ? 16 : 32) : nrb == 50 ? (gap2 ? 9 : 27) : 12;
}

static int vrb_count(int nrb, int gap2)
{
    const int gap = gap_of(nrb, gap2);
    return gap2 ? nrb / (2 * gap) * 2 * gap : 2 * (gap < nrb - gap ? gap : nrb - gap);
}

/* Where virtual block v sits in the given slot (0 or 1). */
static int vrb_to_prb(int nrb, int gap2, int v, int slot)
{
    const int gap = gap_of(nrb, gap2), span = gap2 ? 2 * gap : vrb_count(nrb, 0);
    const int p = nrb <= 26 ? 2 : nrb <= 63 ? 3 : 4;
    const int rows = (span + 4 * p - 1) / (4 * p) * p, nulls = 4 * rows - span;
    const int t = v % span, block = v / span;
    const int by2 = 2 * rows * (t % 2) + t / 2, by4 = rows * (t % 4) + t / 4;
    int n = by4;
    if (nulls && t >= span - nulls) n = by2 - rows + (t % 2 ? 0 : nulls / 2);
    else if (nulls && t % 4 >= 2) n = by4 - nulls / 2;
    if (slot) n = (n + span / 2) % span;
    n += span * block;
    return n < span / 2 ? n : n + gap - span / 2;
}

struct grant {
    int start, len, mcs, tbs, distributed, gap2;
};

/* Type 2 resource indication value over n blocks. */
static void riv_split(int riv, int n, int *start, int *len)
{
    *len = riv / n + 1, *start = riv % n;
    if (*len + *start > n) *len = n - riv / n + 1, *start = n - 1 - *start;
}

/* Format 1C: one bit of gap (wide carriers), a coarse allocation, always distributed, and a size. */
static bool grant_1c(const uint8_t *bits, int size, struct grant *g)
{
    static const uint16_t sizes[32] = {40,  56,  72,  120, 136, 144, 176, 208,  224,  256,  280,
                                       296, 328, 336, 392, 488, 552, 600, 632,  696,  776,  840,
                                       904, 1000, 1064, 1128, 1224, 1288, 1384, 1480, 1608, 1736};
    const int nrb = S->info.nrb, step = nrb < 50 ? 2 : 4, units = vrb_count(nrb, 0) / step;
    const int gap_bit = nrb >= 50;
    int start, len;
    riv_split((int)bits_value(bits + gap_bit, size - gap_bit - 5), units, &start, &len);
    g->distributed = 1, g->gap2 = gap_bit ? bits[0] : 0;
    g->start = start * step, g->len = len * step;
    g->mcs = (int)bits_value(bits + size - 5, 5);
    g->tbs = sizes[g->mcs];
    return len >= 1 && start >= 0 && g->start + g->len <= vrb_count(nrb, g->gap2);
}

static bool grant_1a(const uint8_t *bits, struct grant *g)
{
    const int nrb = S->info.nrb;
    const int riv_bits = nrb == 25 ? 9 : nrb == 50 ? 11 : nrb == 75 ? 12 : 13;
    if (bits[0] != 1) return false;
    g->distributed = bits[1];
    /* for system information the "new data" bit says which gap */
    g->gap2 = g->distributed && nrb >= 50 ? bits[2 + riv_bits + 5 + 3] : 0;
    const int n = g->distributed ? vrb_count(nrb, g->gap2) : nrb;
    riv_split((int)bits_value(bits + 2, riv_bits), n, &g->start, &g->len);
    g->mcs = (int)bits_value(bits + 2 + riv_bits, 5);
    const int tpc_low = bits[2 + riv_bits + 5 + 3 + 1 + 2 + 1];
    if (g->mcs > 26 || g->len < 1 || g->start < 0 || g->start + g->len > n) return false;
    g->tbs = tpc_low ? tbs_prb3[g->mcs] : tbs_prb2[g->mcs];
    return true;
}

/* A format 1A or 1C grant for SI-RNTI in the common search space. */
static bool find_grant(int cce, struct grant *g)
{
    const int nrb = S->info.nrb, size_1a = nrb == 25 ? 25 : nrb == 100 ? 28 : 27;
    const int size_1c = nrb == 25 ? 12 : nrb == 50 ? 13 : nrb == 75 ? 14 : 15;
    for (int level = 4; level <= 8; level += 4) {
        for (int first = 0; first < 16; first += level) {
            if (first + level > cce) continue;
            for (int format = 0; format < 2; format++) {
                const int size = format ? size_1c : size_1a, d = size + 16;
                static float llr[3 * CONV_D];
                uint8_t bits[CONV_D];
                conv_dematch(W->rf.z + 72 * first, 72 * level, d, llr);
                viterbi(llr, d, bits);
                if ((crc_bits(bits, size, 0x1021, 16) ^ 0xffff) != bits_value(bits + size, 16)) continue;
                if (format ? grant_1c(bits, size, g) : grant_1a(bits, g)) return true;
            }
        }
    }
    return false;
}

/* PDSCH and the turbo code */

static int block_size(int bits, int *index)
{
    int i = 0, k = 40;
    while (k < bits && k < MAX_K) k += k < 512 ? 8 : k < 1024 ? 16 : 32, i++;
    *index = i;
    return k >= bits ? k : 0;
}

/* Where the circular buffer of the rate matcher points: stream and position, or a null. */
struct ratematch {
    int k, d, rows, kpi, j;
};
static const uint8_t turbo_columns[32] = {0, 16, 8, 24, 4, 20, 12, 28, 2, 18, 10, 26, 6, 22, 14, 30,
                                          1, 17, 9, 25, 5, 21, 13, 29, 3, 19, 11, 27, 7, 23, 15, 31};

static void ratematch_init(struct ratematch *r, int k, int rv)
{
    r->k = k, r->d = k + 4;
    r->rows = (r->d + 31) / 32;
    r->kpi = 32 * r->rows;
    const int ncb = 3 * r->kpi;
    r->j = r->rows * (2 * ((ncb + 8 * r->rows - 1) / (8 * r->rows)) * rv + 2);
}

static void ratematch_put(struct ratematch *r, float v)
{
    const int nd = r->kpi - r->d;
    for (;;) {
        const int j = r->j % (3 * r->kpi);
        int stream = 0, p = j;
        if (j >= r->kpi) stream = 1 + ((j - r->kpi) & 1), p = (j - r->kpi) / 2;
        const int col = p / r->rows, row = p % r->rows;
        int lin = row * 32 + turbo_columns[col];
        if (stream == 2) lin = (turbo_columns[col] + 32 * row + 1) % r->kpi;
        r->j++;
        if (lin >= nd) {
            S->soft[stream][lin - nd] += v;
            return;
        }
    }
}

/* This burst's share of the block (symbols cfi..13 of the allocation) into S->soft. */
static int pdsch(struct burst *b, float slope, float nv, int cfi, int k, int rv)
{
    const int ports = S->info.ports, pci = S->pci, n = nsc();
    struct ratematch r;
    ratematch_init(&r, k, rv);
    struct gold g;
    gold_init(&g, 0xffffu * 16384 + (uint32_t)b->sf * 512 + pci);
    int used = 0;
    static uint8_t mine[2][100]; /* per slot: which blocks carry the SIB */
    memset(mine, 0, sizeof(mine));
    for (int slot = 0; slot < 2; slot++)
        for (int v = S->info.rb_start; v < S->info.rb_start + S->info.rb_len; v++)
            mine[slot][S->info.distributed ? vrb_to_prb(S->info.nrb, S->info.gap2, v, slot) : v] = 1;
    for (int s = cfi; s < 14; s++) {
        const bool here = symbol(b, s, W->rf.y);
        const int l = s % 7;
        const bool crs = l == 0 || l == 4 || (l == 1 && ports == 4);
        const bool sync = b->sf == 5 && (s == 5 || s == 6); /* SSS and PSS */
        int re[4], m = 0;
        for (int i = 0; i < n; i++) {
            if (!mine[s / 7][i / 12]) continue;
            if (crs) {
                /* one port alone leaves port 1's places to data */
                if (ports == 1 ? (i % 6 == ((l == 0 ? 0 : 3) + pci % 6) % 6) : (i % 3 == pci % 3)) continue;
            }
            if (sync && i >= n / 2 - 36 && i < n / 2 + 36) continue;
            re[m++] = i;
            if (m < ports) continue;
            m = 0;
            float out[8] = {0};
            if (here) demap(re, ports, s, slope, nv, out);
            for (int j = 0; j < 2 * ports; j++) ratematch_put(&r, gold_bit(&g) ? -out[j] : out[j]);
        }
        used += here;
    }
    return used;
}

/* One max-log-MAP pass over n = k + 3 steps (the last three are the tail). out[t]: a posteriori LLR. */
static void bcjr(const float *sys, const float *par, int k, float *out)
{
    static uint8_t next[8][2], parity[8][2];
    for (int s = 0; s < 8; s++)
        for (int u = 0; u < 2; u++) {
            const int s1 = s >> 2 & 1, s2 = s >> 1 & 1, s3 = s & 1, fb = u ^ s2 ^ s3;
            parity[s][u] = (uint8_t)(fb ^ s1 ^ s3);
            next[s][u] = (uint8_t)(fb << 2 | s1 << 1 | s2);
        }
    float (*a)[8] = W->turbo.alpha;
    for (int s = 0; s < 8; s++) a[0][s] = s ? -1e9f : 0;
    const int n = k + 3;
    for (int t = 0; t < n; t++) {
        float m[8], top = -1e30f;
        for (int s = 0; s < 8; s++) m[s] = -1e30f;
        for (int s = 0; s < 8; s++)
            for (int u = 0; u < 2; u++) {
                const float v = a[t][s] + 0.5f * ((u ? -sys[t] : sys[t]) + (parity[s][u] ? -par[t] : par[t]));
                if (v > m[next[s][u]]) m[next[s][u]] = v;
            }
        for (int s = 0; s < 8; s++)
            if (m[s] > top) top = m[s];
        for (int s = 0; s < 8; s++) a[t + 1][s] = m[s] - top;
    }
    float beta[8];
    for (int s = 0; s < 8; s++) beta[s] = s ? -1e9f : 0;
    for (int t = n - 1; t >= 0; t--) {
        float m[8], best[2] = {-1e30f, -1e30f}, top = -1e30f;
        for (int s = 0; s < 8; s++) {
            m[s] = -1e30f;
            for (int u = 0; u < 2; u++) {
                const float g = 0.5f * ((u ? -sys[t] : sys[t]) + (parity[s][u] ? -par[t] : par[t]));
                const float v = g + beta[next[s][u]];
                if (v > m[s]) m[s] = v;
                if (a[t][s] + v > best[u]) best[u] = a[t][s] + v;
            }
            if (m[s] > top) top = m[s];
        }
        for (int s = 0; s < 8; s++) beta[s] = m[s] - top;
        if (t < k) out[t] = best[0] - best[1];
    }
}

/* Decode S->soft; true if the transport block's CRC-24A holds. */
static bool turbo(int k, int index, int tbs, uint8_t *block)
{
    float *sys = W->turbo.sys, *par = W->turbo.par, *apri = W->turbo.apri, *ext = W->turbo.ext;
    float *out = W->turbo.out, *sysi = W->turbo.sysi;
    uint16_t *qpp = W->turbo.qpp;
    float *const *d = S->soft;
    for (int i = 0; i < k; i++) qpp[i] = (uint16_t)(((uint64_t)qpp_f1[index] * i + (uint64_t)qpp_f2[index] * i * i) % k);
    for (int i = 0; i < k; i++) sysi[i] = d[0][qpp[i]], apri[i] = 0;
    for (int it = 0; it < TURBO_ITERS; it++) {
        for (int i = 0; i < k; i++) sys[i] = d[0][i] + apri[i], par[i] = d[1][i];
        sys[k] = d[0][k], sys[k + 1] = d[2][k], sys[k + 2] = d[1][k + 1];
        par[k] = d[1][k], par[k + 1] = d[0][k + 1], par[k + 2] = d[2][k + 1];
        bcjr(sys, par, k, out);
        for (int i = 0; i < k; i++) ext[i] = 0.75f * (out[i] - sys[i]);
        for (int i = 0; i < k; i++) sys[i] = sysi[i] + ext[qpp[i]], par[i] = d[2][i];
        sys[k] = d[0][k + 2], sys[k + 1] = d[2][k + 2], sys[k + 2] = d[1][k + 3];
        par[k] = d[1][k + 2], par[k + 1] = d[0][k + 3], par[k + 2] = d[2][k + 3];
        bcjr(sys, par, k, out);
        for (int i = 0; i < k; i++) apri[qpp[i]] = 0.75f * (out[i] - sys[i]);
        static uint8_t bits[MAX_K];
        for (int i = 0; i < k; i++) bits[qpp[i]] = out[i] < 0;
        int ones = 0;
        for (int i = 0; i < tbs; i++) ones |= bits[i];
        const int fill = k - tbs - 24; /* leading filler bits, zero */
        if (ones && crc_bits(bits + fill, tbs, 0x864cfb, 24) == bits_value(bits + fill + tbs, 24)) {
            memcpy(block, bits + fill, tbs);
            return true;
        }
    }
    return false;
}

/* SIB1 (36.331, unaligned PER) */

struct reader {
    const uint8_t *bits;
    int n, at;
};
static uint32_t take(struct reader *r, int n)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++, r->at++) v = v << 1 | (r->at < r->n ? r->bits[r->at] : 0);
    return v;
}

static bool parse_sib1(const uint8_t *bits, int n)
{
    struct reader r = {bits, n, 0};
    struct sib_info *o = &S->info;
    if (take(&r, 1) != 0 || take(&r, 1) != 1) return false; /* c1, systemInformationBlockType1 */
    const int p_max = take(&r, 1);
    take(&r, 2); /* tdd-Config, nonCriticalExtension */
    const int csg = take(&r, 1);
    o->plmns = take(&r, 3) + 1;
    if (o->plmns > 6) return false;
    char mcc[4] = "???";
    for (int i = 0; i < o->plmns; i++) {
        if (take(&r, 1))
            for (int j = 0; j < 3; j++) mcc[j] = (char)('0' + take(&r, 4));
        memcpy(o->mcc[i], mcc, 4);
        const int digits = 2 + take(&r, 1);
        for (int j = 0; j < digits; j++) o->mnc[i][j] = (char)('0' + take(&r, 4));
        o->mnc[i][digits] = 0;
        take(&r, 1); /* cellReservedForOperatorUse */
    }
    o->tac = take(&r, 16);
    o->cell_id = take(&r, 28);
    o->barred = take(&r, 1) == 0;
    take(&r, 2); /* intraFreqReselection, csg-Indication */
    if (csg) take(&r, 27);
    const int offset = take(&r, 1);
    o->q_rxlevmin_dbm = 2 * ((int)take(&r, 6) - 70);
    if (offset) take(&r, 3);
    if (p_max) take(&r, 6);
    o->band = take(&r, 6) + 1;
    return r.at <= n;
}

/* Bursts */

void sib_expect(double carrier_hz, int64_t phase_time_us, float hint_hz)
{
    if (!S) return;
    S->carrier_hz = carrier_hz, S->phase_time_us = phase_time_us;
    S->near_hz = S->info.cfo_hz = hint_hz;
}

static int64_t half_of(int offset_us, int64_t call_us)
{
    const int64_t d = call_us - offset_us - S->ref_us;
    return (d + (d >= 0 ? 2500 : -2500)) / 5000;
}

/* Where this burst holds the cell: fills b. 0: nothing to be seen, else how clear the pilots' echo is. */
static float align(struct burst *b, const uint32_t *words, int n, int offset_us, int64_t call_us, int64_t half)
{
    *b = (struct burst){.w = words, .n = n, .have = -1};
    float mi = 0, mq = 0;
    for (int i = 0; i < n; i++) {
        mi += (float)((int32_t)(words[i] << 22) >> 22);
        mq += (float)((int32_t)(words[i] << 12) >> 22);
    }
    b->mean_i = mi / n, b->mean_q = mq / n;
    const int nominal = (SIB_LEAD_US - offset_us) * 1536 / 100; /* units */
    const int slot_bin = track_offset(b);
    S->have_coarse = slot_bin >= 0;
    S->coarse = coarse_delay(slot_bin, nominal);
    const int centre = nominal + S->coarse; /* the echo is searched around this */
    b->s0 = centre;

    /* Which subframe, and where exactly: the pilots' echo. */
    static float prof[CIR_LEN], other[CIR_LEN];
    int delay = 0, delay5 = 0;
    float sure;
    if (S->parity >= 0) {
        b->sf = ((half - S->parity) & 1) ? 5 : 0;
        sure = timing(b, b->sf, prof, &delay);
    } else {
        sure = timing(b, 0, prof, &delay);
        const float sure5 = timing(b, 5, other, &delay5);
        b->sf = sure5 > sure ? 5 : 0;
        if (sure5 > sure) sure = sure5, delay = delay5, memcpy(prof, other, sizeof(prof));
    }
    if (sure <= 0) return 0;
    /* The accumulated profile says where the cell is, this burst's own where exactly: the capture's start
     * jitters by about a microsecond, more than the channel fit's delay window. */
    float peak = 0, sum = 0;
    int best = 0;
    for (int d = 0; d < CIR_LEN; d++) {
        S->cir[d] = 0.9f * S->cir[d] + prof[d];
        sum += S->cir[d];
        if (S->cir[d] > peak) peak = S->cir[d], best = d;
    }
    int here = best;
    float top = -1;
    for (int d = best - JITTER; d <= best + JITTER; d++)
        if (d >= 0 && d < CIR_LEN && prof[d] > top) top = prof[d], here = d;
    if (S->parity < 0) {
        /* sure of the subframe only with a clear echo */
        if (sure < 4.0f && !(peak * CIR_LEN > 4.0f * sum)) return 0;
    }
    b->s0 = centre + here + CIR_FROM - EARLY;
    S->lag = S->coarse + best + CIR_FROM;
    return sure;
}

bool sib_measure(const uint32_t *words, int n, int offset_us, int64_t call_us, float *signal, float *noise_power)
{
    if (!S || !S->mib) return false;
    struct burst b;
    if (align(&b, words, n, offset_us, call_us, half_of(offset_us, call_us)) < 4.0f) return false;
    float nv[4], slope;
    if (!channel(&b, nv, &slope) || S->ref_signal <= 0 || S->ref_noise <= 0) return false;
    const float full = 512.0f * S->nfft; /* the FFT of a full scale tone */
    *signal = S->ref_signal / (full * full);
    *noise_power = S->ref_noise / (full * full);
    return true;
}

enum sib_event sib_feed(const uint32_t *words, int n, int offset_us, int64_t call_us)
{
    if (!S) return SIB_NOTHING;
    if (!S->have_ref) S->ref_us = call_us - offset_us, S->have_ref = 1;
    S->info.captures++;
    /* No MIB for this long: the offset may be a subcarrier away (a warm crystal is off by more than 7.5 kHz
     * at 2.6 GHz). Start over in the next range. */
    if (!S->mib && ++S->in_range > RANGE_BURSTS) {
        S->range = (S->range + 1) % 3, S->in_range = 0;
        S->near_hz = S->info.cfo_hz = ranges[S->range];
        S->parity = -1, S->info.sf0_captures = 0, S->shift_us = 0, S->lag = 0;
        memset(S->cir, 0, sizeof(S->cir));
        clear_pbch();
    }
    const int64_t half = half_of(offset_us, call_us);
    struct burst b;
    const float sure = align(&b, words, n, offset_us, call_us, half);
    if (sure <= 0) return SIB_NOTHING;

    if (!S->mib) {
        if (b.sf != 0) return SIB_NOTHING;
        const int parity_before = S->parity;
        if (parity_before < 0) S->parity = (int)(half & 1);
        const enum sib_event ev = mib_feed(&b, half);
        /* From here on stay around what worked, also when it sits at the edge of its range. */
        if (ev == SIB_GOT_MIB) S->near_hz = S->info.cfo_hz;
        /* Until the MIB has passed its CRC the subframe number is a guess: keep it only on a clear echo. */
        if (ev != SIB_GOT_MIB && parity_before < 0 && sure < 5.0f) S->parity = -1, S->info.sf0_captures = 0,
            clear_pbch();
        /* A wrong subframe number would never pass: after a while, ask again. */
        if (ev != SIB_GOT_MIB && S->info.sf0_captures >= 12)
            S->parity = -1, S->info.sf0_captures = 0, clear_pbch();
        return ev;
    }

    if (b.sf != 5) return SIB_NOTHING;
    const int sfn = (int)((S->info.sfn + (half - 1 - S->mib_half) / 2) & 1023);
    if (sfn & 1) return SIB_NOTHING; /* SIB1: subframe 5 of even frames */
    float nv4[4], slope;
    if (!channel(&b, nv4, &slope)) return SIB_NOTHING;
    const float nv = noise(nv4, S->info.ports);
    int cfi = S->info.nrb > 10 ? 1 : 2;
    enum sib_event ev = SIB_NOTHING;
    const int cce = S->info.phich_ext ? 0 : pdcch(&b, slope, nv, &cfi);
    if (cce) {
        struct grant g;
        if (find_grant(cce, &g)) {
            if (S->info.tbs != g.tbs || S->info.rb_start != g.start || S->info.rb_len != g.len ||
                S->info.distributed != g.distributed || S->info.gap2 != g.gap2)
                clear_soft();
            S->info.rb_start = g.start, S->info.rb_len = g.len, S->info.mcs = g.mcs, S->info.tbs = g.tbs;
            S->info.distributed = g.distributed, S->info.gap2 = g.gap2;
            ev = SIB_GOT_DCI;
        }
    }
    if (!S->info.tbs) return ev; /* no grant seen yet: a late burst can't be used */
    int index;
    const int k = block_size(S->info.tbs + 24, &index);
    if (!k) return ev;
    const int rv = (3 * ((sfn / 2) % 4) + 1) / 2 % 4;
    pdsch(&b, slope, nv, cfi, k, rv);
    S->info.sib_captures++;
    static uint8_t block[MAX_K];
    if (!turbo(k, index, S->info.tbs, block) || !parse_sib1(block, S->info.tbs)) return ev;
    S->info.len = S->info.tbs / 8 < (int)sizeof(S->info.raw) ? S->info.tbs / 8 : (int)sizeof(S->info.raw);
    for (int i = 0; i < S->info.len; i++) S->info.raw[i] = (uint8_t)bits_value(block + 8 * i, 8);
    return SIB_GOT_SIB1;
}

int64_t sib_next(int64_t now_us, int pss_phase_us, int *offset_us)
{
    const int offset = (S && (S->alternate++ & 1)) ? SIB_LATE_US : 0;
    *offset_us = offset;
    /* The crystal drifts against the network: once the cell has moved 2.5 us, move the grid after it. */
    if (S && abs(S->lag) > 40) {
        const int us = S->lag * 100 / 1536, moved = us * 1536 / 100;
        /* the profile moves with it, unless it is kept relative to the prefixes */
        for (int i = 0; i < CIR_LEN && !S->have_coarse; i++) {
            const int d = moved > 0 ? i : CIR_LEN - 1 - i, from = d + moved;
            S->cir[d] = from >= 0 && from < CIR_LEN ? S->cir[from] : 0;
        }
        S->shift_us += us, S->lag -= moved;
    }
    /* How far the cell has slid since pss_phase_us was measured. */
    const int slid = S && S->carrier_hz > 0
                         ? (int)lround(-(double)S->info.cfo_hz / S->carrier_hz * (double)(now_us - S->phase_time_us))
                         : 0;
    const int phase = ((pss_phase_us + slid + (S ? S->shift_us : 0) - SIB_PSS_IN_SUBFRAME_US - SIB_LEAD_US) % 5000 +
                       5000) % 5000;
    int64_t at = (now_us / 5000 - 1) * 5000 + phase + offset;
    while (at < now_us + 100) at += 5000;
    if (!S || !S->have_ref || S->parity < 0) return at;
    for (int tries = 0; tries < 16; tries++, at += 5000) {
        const int64_t half = half_of(offset, at);
        const int sf5 = (int)((half - S->parity) & 1);
        if (!S->mib) {
            if (!sf5) return at;
        } else if (sf5 && !(((S->info.sfn + (half - 1 - S->mib_half) / 2) & 1023) & 1)) {
            return at;
        }
    }
    return at;
}
