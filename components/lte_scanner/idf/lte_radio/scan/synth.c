/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Test bursts for the selftest and the PC test: PSS and SSS of one cell (FDD, normal CP) in noise. */
#include <math.h>

#include "cell_search.h"

void cs_sss_values(int nid1, int nid2, int sf, int8_t d[62]);

void cs_synth_words(uint32_t *words, int n, int at, int pci, int sf, float cfo_hz, float amp, float noise,
		    uint32_t *seed)
{
	const int cp = 75, len = 1067, lead = 1067 + 75; /* 16 MS/s: CP 4.7 us, symbol 66.7 us */
	const float two_pi = 6.28318530718f, g = amp / sqrtf(62.0f);
	int8_t sss[62];
	cs_sss_values(pci / 3, pci % 3, sf ? 1 : 0, sss);
	for (int k = 0; k < n; k++) {
		float re = noise * cs_gauss(seed), im = noise * cs_gauss(seed);
		for (int sym = 0; sym < 2; sym++) {
			const int start = at - sym * lead; /* sym 1: the SSS, the symbol before */
			if (k < start - cp || k >= start + len) continue;
			const float t = (float)(k - start) / CS_RAW_HZ; /* the CP: the symbol's end, t < 0 */
			for (int i = 0; i < 62; i++) {
				float dr = sss[i], di = 0;
				if (sym == 0) cs_pss_value(pci % 3, i, &dr, &di);
				const float a = two_pi * (cs_tone_hz(i) + cfo_hz) * ((float)(k - at) / CS_RAW_HZ);
				const float b = two_pi * cs_tone_hz(i) * t - two_pi * cs_tone_hz(i) * ((float)(k - at) / CS_RAW_HZ);
				const float ph = a + b, c = cosf(ph), s = sinf(ph);
				re += g * (dr * c - di * s);
				im += g * (dr * s + di * c);
			}
		}
		const int qi = (int)lroundf(fmaxf(-512.0f, fminf(511.0f, re)));
		const int qq = (int)lroundf(fmaxf(-512.0f, fminf(511.0f, im)));
		words[k] = ((uint32_t)(qi & 0x3ff) << 10) | (uint32_t)(qq & 0x3ff);
	}
}
