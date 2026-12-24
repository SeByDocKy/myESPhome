/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Single-precision sin/cos for the hot loops. The C library's sinf/cosf compute in double, which the S31
 * (single-precision FPU) emulates in software. Include after <math.h>. Error below 2e-4. */
#pragma once

static inline float fm_sinf(float x)
{
    const float t = x * 0.15915494309f; /* turns */
    float r = t - (float)(int)(t + (t < 0 ? -0.5f : 0.5f)); /* [-0.5, 0.5] */
    if (r > 0.25f) r = 0.5f - r;
    else if (r < -0.25f) r = -0.5f - r;
    const float a = r * 6.28318530718f, a2 = a * a;
    return a * (1.0f + a2 * (-1.6666667e-1f + a2 * (8.3333333e-3f + a2 * -1.9841270e-4f)));
}
static inline float fm_cosf(float x) { return fm_sinf(x + 1.57079632679f); }

#define sinf fm_sinf
#define cosf fm_cosf
