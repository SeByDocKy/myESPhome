/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What the scanner needs from ESP-SDR's S31 receiver (defined in receiver.c). Receive only. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

void s31_radio_tune(unsigned mhz);
/* A fixed receive gain (an index into the radio's gain table, not dB), so that levels compare; -1: the AGC. */
void s31_radio_set_gain(int index);
/* 16380 samples at 8 MS/s; NULL on a capture error. */
const uint32_t *s31_radio_capture(int msps, unsigned *us); /* msps: 20 or 40; us: measured duration */
/* 64 KB of the reserved RF SRAM that snapshots never use. */
void *s31_radio_scratch(void);
/* The 64 KB capture buffer (16380 words). */
uint32_t *s31_radio_buffer(void);
/* Take the Wi-Fi radio for receive-only captures, and give it back (Wi-Fi driver stopped). */
bool s31_radio_open(void);
void s31_radio_close(void);
