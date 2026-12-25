/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Averaged power spectrum of the captures, and its strongest narrow lines. An LTE carrier is flat over a few
 * hundred kHz: a line far above its neighbourhood is not one of its subcarriers. */
#include "spur.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f
#define HALF_WINDOW 64 /* bins each side that make the neighbourhood: +-312 kHz at 20 MS/s */

struct work {
    float re[SPUR_NFFT], im[SPUR_NFFT];
    float tw_re[SPUR_NFFT / 2], tw_im[SPUR_NFFT / 2];
    float window[SPUR_NFFT];
    float power[SPUR_NFFT];
};

static struct work *W;
static float rate;

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static void *get_memory(size_t bytes)
{
    return heap_caps_malloc_prefer(bytes, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
}
#else
static void *get_memory(size_t bytes) { return malloc(bytes); }
#endif

bool spur_reset(void)
{
    if (!W) {
        W = get_memory(sizeof(*W));
        if (!W) return false;
        for (int k = 0; k < SPUR_NFFT / 2; k++) {
            W->tw_re[k] = cosf(2 * PI_F * k / SPUR_NFFT);
            W->tw_im[k] = -sinf(2 * PI_F * k / SPUR_NFFT);
        }
        for (int k = 0; k < SPUR_NFFT; k++) W->window[k] = 0.5f - 0.5f * cosf(2 * PI_F * k / SPUR_NFFT);
    }
    memset(W->power, 0, sizeof(W->power));
    return true;
}

static void fft(void)
{
    float *re = W->re, *im = W->im;
    for (int i = 1, j = 0; i < SPUR_NFFT; i++) {
        int bit = SPUR_NFFT >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i];
            re[i] = re[j], re[j] = t;
            t = im[i];
            im[i] = im[j], im[j] = t;
        }
    }
    for (int len = 2; len <= SPUR_NFFT; len <<= 1) {
        const int half = len / 2, step = SPUR_NFFT / len;
        for (int i = 0; i < SPUR_NFFT; i += len)
            for (int k = 0; k < half; k++) {
                const float wr = W->tw_re[k * step], wi = W->tw_im[k * step];
                const int a = i + k, b = a + half;
                const float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr, im[b] = im[a] - xi;
                re[a] += xr, im[a] += xi;
            }
    }
}

void spur_add(const uint32_t *words, int n, float sample_rate)
{
    if (!W) return;
    rate = sample_rate;
    for (int at = 0; at + SPUR_NFFT <= n; at += SPUR_NFFT) {
        for (int k = 0; k < SPUR_NFFT; k++) {
            const uint32_t v = words[at + k];
            /* I in the low 10 bits, Q above, mirrored: hence the sign */
            W->re[k] = W->window[k] * (float)((int32_t)(v << 22) >> 22);
            W->im[k] = -W->window[k] * (float)((int32_t)(v << 12) >> 22);
        }
        fft();
        for (int k = 0; k < SPUR_NFFT; k++) W->power[k] += W->re[k] * W->re[k] + W->im[k] * W->im[k];
    }
}

static int compare(const void *a, const void *b)
{
    const float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

int spur_top(struct spur out[SPUR_TOP])
{
    if (!W) return 0;
    int found = 0;
    /* within +-9 MHz of the LO, away from the DC spike; a signed bin k is stored at k mod SPUR_NFFT */
    const int edge = (int)(9.0e6f / rate * SPUR_NFFT);
    for (int k = -edge; k <= edge; k++) {
        if (k > -6 && k < 6) continue;
        const float here = W->power[(k + SPUR_NFFT) % SPUR_NFFT];
        if (here <= W->power[(k - 1 + SPUR_NFFT) % SPUR_NFFT] || here < W->power[(k + 1 + SPUR_NFFT) % SPUR_NFFT])
            continue;
        float around[2 * HALF_WINDOW];
        int m = 0;
        for (int d = 3; d <= HALF_WINDOW; d++) {
            around[m++] = W->power[(k - d + SPUR_NFFT) % SPUR_NFFT];
            around[m++] = W->power[(k + d + SPUR_NFFT) % SPUR_NFFT];
        }
        qsort(around, m, sizeof(float), compare);
        const float db = 10.0f * log10f(here / (around[m / 2] + 1e-9f) + 1e-9f);
        if (found == SPUR_TOP && db <= out[found - 1].db) continue;
        if (found < SPUR_TOP) found++;
        int i = found - 1;
        for (; i > 0 && out[i - 1].db < db; i--) out[i] = out[i - 1];
        out[i] = (struct spur){.offset_hz = (float)k * rate / SPUR_NFFT, .db = db};
    }
    return found;
}
