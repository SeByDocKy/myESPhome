/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Background LTE cell scanner (receive only). One task owns the radio; the caller talks to it through
 * these functions, from one thread. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LTE_MAX_CARRIERS 8

struct lte_carrier_config {
    char name[16];
    uint32_t khz; /* downlink centre */
    uint16_t nrb; /* 75: 15 MHz, 100: 20 MHz */
};

struct lte_result {
    uint8_t carrier;
    uint16_t pci, tac;
    uint32_t cell_id;
    char mcc[4], mnc[4];
    float score; /* SSS detection score */
    float cfo_hz; /* carrier offset measured while reading the cell */
    /* Cell reference signals: power per resource element in dB below full scale at the measurement gain (not
     * dBm), and over noise and interference. NAN: not measured. */
    float signal_db, snr_db;
};

enum { LTE_LOG_ERROR, LTE_LOG_WARNING, LTE_LOG_INFO, LTE_LOG_DEBUG };
/* Called from the scan task. Set it before lte_engine_start(). */
typedef void (*lte_log_fn)(int level, const char *message);
void lte_engine_set_log(lte_log_fn sink);
/* Diagnostic: print the captures of the first failed read on the console. Set it before lte_engine_start(). */
void lte_engine_set_dump(bool enabled);
/* Print the captures of each carrier's first search that locks on a signal but confirms no cell. */
void lte_engine_set_search_dump(bool enabled);

/* Receive gain used while measuring a cell's signal, an index into the radio's gain table. Set it before
 * lte_engine_start(). */
void lte_engine_set_measure_gain(int index);
/* How long to wait for the MIB of an already known cell before giving up on measuring it. */
void lte_engine_set_measure_timeout(int seconds);

/* Start the task. false: no memory, or already started. */
bool lte_engine_start(const struct lte_carrier_config *carriers, int n, uint32_t scan_interval_ms,
                      uint32_t retry_interval_ms);
/* A cell read since the last call. */
bool lte_engine_poll(struct lte_result *out);
void lte_engine_set_enabled(bool enabled);
/* Release the radio (Wi-Fi driver stopped) and wait for it, up to timeout_ms; and take it back. */
bool lte_engine_suspend(uint32_t timeout_ms);
void lte_engine_resume(void);
/* Forget what was read and what failed. */
void lte_engine_rescan(void);

#ifdef __cplusplus
}
#endif
