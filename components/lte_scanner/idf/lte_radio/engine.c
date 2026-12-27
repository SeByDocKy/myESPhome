/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* The scan loop of the S31 LTE scanner, as a background task (receive only). */
#include <math.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "lte_log.h"
#include "esp_timer.h"

#include "deep.h"
#include "dump.h"
#include "lte_radio.h"
#include "s31_radio.h"
#include "scan_dsp.h"
#include "sib.h"
#include "spur.h"


static struct lte_carrier_config carriers[LTE_MAX_CARRIERS];
static int n_carriers;
static uint32_t scan_interval_ms, retry_interval_ms;
static QueueHandle_t results;
static SemaphoreHandle_t released;
static atomic_bool enabled = true, suspended, rescan_asked;
static bool dump_wanted; /* one failed read per boot */
static bool search_dump_wanted, search_dumped[LTE_MAX_CARRIERS]; /* one empty search per carrier and boot */

#define BURSTS 40

static lte_log_fn log_sink;

void lte_log(int level, const char *fmt, ...)
{
    if (!log_sink) return;
    char line[160];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    log_sink(level, line);
}

void lte_engine_set_log(lte_log_fn sink) { log_sink = sink; }

void lte_engine_set_dump(bool on) { dump_wanted = on; }

void lte_engine_set_search_dump(bool on) { search_dump_wanted = on; }

long scan_now_us(void) { return (long)esp_timer_get_time(); }

/* The caller wants the radio, or the scan stopped: leave what is being done. */
static bool halt(void) { return atomic_load(&suspended) || !atomic_load(&enabled) || atomic_load(&rescan_asked); }

/* Is the whole chain sound on this chip? One synthetic cell, PCI 123. */
static void selftest(void)
{
    uint32_t *w = s31_radio_buffer(); /* the capture buffer is free before the first capture */
    static struct scan_table t;
    uint32_t seed = 1;
    /* The synthesiser runs at 16 MS/s: interpolate to 20, shift to +1.5 MHz, mirror like the S31. */
    cs_synth_words(w, SCAN_RAW_MAX, 8000, 123, 0, 4000.0f, 200.0f, 20.0f, &seed); /* I high */
    for (int k = SCAN_RAW_MAX - 1; k >= 0; k--) { /* in place, from the end: sources are below k */
        const int a = k * 4 / 5;
        const float f = (k * 4 % 5) / 5.0f;
        const uint32_t v = w[a], v1 = w[a + 1];
        const float i = (1 - f) * ((int32_t)(v << 12) >> 22) + f * ((int32_t)(v1 << 12) >> 22);
        const float q = (1 - f) * ((int32_t)(v << 22) >> 22) + f * ((int32_t)(v1 << 22) >> 22);
        const float ph = 6.28318530718f * 1500000.0f / 20.0e6f * (k % 40);
        const int ri = (int)lroundf(i * cosf(ph) - q * sinf(ph)), rq = (int)lroundf(i * sinf(ph) + q * cosf(ph));
        w[k] = ((uint32_t)(-rq & 0x3ff) << 10) | (uint32_t)(ri & 0x3ff);
    }
    const int64_t t0 = esp_timer_get_time();
    scan_dsp_burst(w, SCAN_RAW_MAX, 1500000.0f, &t);
    lte_log(LTE_LOG_INFO, "selftest: %s (%d ms)", t.n == 1 && t.cell[0].pci == 123 ? "OK" : "FAILED",
             (int)((esp_timer_get_time() - t0) / 1000));
}

#define SEARCH_STEP_US 625   /* 0.83 ms captures stepped through the 5 ms PSS period */
#define LOCK_MIN_PSS 0.35f   /* PSS worth aiming at */
#define LOCK_PSS_AT_US 400   /* where the PSS should land in a locked capture */

/* Wait for the next instant equal to phase_us modulo the PSS period. */
static void wait_phase(int phase_us)
{
    int64_t at = (esp_timer_get_time() / 5000) * 5000 + phase_us;
    while (at < esp_timer_get_time() + 50) at += 5000;
    while (esp_timer_get_time() < at) {}
}

/* For deep_find(), which computes for seconds: let the idle task in, and tell it to stop. */
static bool breathe(void)
{
    vTaskDelay(1);
    return halt();
}

static int64_t peak_time[3]; /* when the capture that set best_us[r] was asked for */
static float board_ppm;      /* the crystal's error as last measured, offset over carrier; 0: not yet */

/* BURSTS captures into t: stepped through the period (lock_us < 0) or all at the same instant of it.
 * best_us[r]: the instant (mod 5000) of root r's strongest PSS. record: keep them for dump_print();
 * deep: keep them for deep_find(), or NULL. Returns the captures done. */
static int collect(int lock_us, float offset, struct scan_table *t, int best_us[3], float *power, bool record,
                   struct deep *deep)
{
    int ok = 0;
    for (int k = 0; k < BURSTS && !halt(); k++) {
        wait_phase(lock_us < 0 ? (k * SEARCH_STEP_US) % 5000 : lock_us);
        const int64_t called = esp_timer_get_time();
        unsigned us;
        const uint32_t *w = s31_radio_capture(20, &us);
        if (!w) continue;
        ok++;
        if (record) dump_add(w, SCAN_RAW_MAX, 0, called);
        float p = 0;
        for (int m = 0; m < SCAN_RAW_MAX; m++) {
            const float i = (float)((int32_t)(w[m] << 22) >> 22), q = (float)((int32_t)(w[m] << 12) >> 22);
            p += i * i + q * q;
        }
        *power += p / SCAN_RAW_MAX;
        if (lock_us < 0) spur_add(w, SCAN_RAW_MAX, 20.0e6f); /* diagnostic: the whole period only */
        if (deep) deep_add(deep, w, SCAN_RAW_MAX, offset, called);
        const float before[3] = {t->pss_metric[0], t->pss_metric[1], t->pss_metric[2]};
        scan_dsp_burst(w, SCAN_RAW_MAX, offset, t);
        for (int r = 0; r < 3; r++)
            if (t->pss_metric[r] > before[r])
                best_us[r] = (int)((called + t->pss_us[r]) % 5000), peak_time[r] = called;
        vTaskDelay(1);
    }
    return ok;
}

#define CANDIDATES 4

struct candidate { int pci, root; float score; };

static void add_candidate(struct candidate *c, int *n, int pci, int root, float score)
{
    for (int k = 0; k < *n; k++)
        if (c[k].pci == pci) return; /* two sets of captures can show the same cell */
    int at = *n;
    while (at && c[at - 1].score < score) at--;
    if (at == CANDIDATES) return;
    if (*n < CANDIDATES) (*n)++;
    for (int k = *n - 1; k > at; k--) c[k] = c[k - 1];
    c[at] = (struct candidate){pci, root, score};
}

#define DECODE_MIB_S 30 /* give up on a cell without its MIB after this long */
#define DECODE_ALL_S 90 /* and without its SIB1 after this long */

#define MEASURE_BURSTS 8 /* averaged */
#define MEASURE_TRIES 16
#define MEASURE_MIN 3

static int measure_gain = 60;
static int measure_timeout_s = 20; /* a cell already known is only measured if its MIB comes this fast */

void lte_engine_set_measure_gain(int index) { measure_gain = index; }
void lte_engine_set_measure_timeout(int seconds) { measure_timeout_s = seconds; }

/* Right after the MIB, with the decoder still on the cell: its signal and SNR, at a fixed receive gain. */
static void measure(int pci, int pss_phase, struct lte_result *out)
{
    float signal = 0, noise = 0;
    int got = 0, clipped = 0, samples = 0;
    s31_radio_set_gain(measure_gain);
    for (int k = 0; k < MEASURE_TRIES && got < MEASURE_BURSTS && !halt(); k++) {
        vTaskDelay(1);
        int offset;
        const int64_t at = sib_next(esp_timer_get_time(), pss_phase, &offset);
        while (esp_timer_get_time() < at) {}
        const int64_t called = esp_timer_get_time();
        unsigned us;
        const uint32_t *w = s31_radio_capture(20, &us);
        if (!w) continue;
        for (int m = 0; m < SCAN_RAW_MAX; m++) {
            const int i = (int32_t)(w[m] << 22) >> 22, q = (int32_t)(w[m] << 12) >> 22;
            clipped += i >= 511 || i <= -512 || q >= 511 || q <= -512;
        }
        samples += SCAN_RAW_MAX;
        float s, n;
        if (!sib_measure(w, SCAN_RAW_MAX, offset, called, &s, &n)) continue;
        signal += s, noise += n, got++;
    }
    s31_radio_set_gain(-1);
    if (got < MEASURE_MIN) {
        lte_log(LTE_LOG_DEBUG, "PCI %d: signal not measured (%d usable bursts)", pci, got);
        return;
    }
    out->signal_db = 10.0f * log10f(signal / got);
    out->snr_db = 10.0f * log10f(signal / noise);
    lte_log(LTE_LOG_DEBUG, "PCI %d: signal %.1f dB, SNR %.1f dB (%d bursts, gain %d, %.2f%% of samples clipped)", pci,
             (double)out->signal_db, (double)out->snr_db, got, measure_gain, 100.0 * clipped / (samples ? samples : 1));
}

/* Read a cell's MIB and SIB1: who runs it, where it is. mib_only: a known cell, only to be measured. Fills
 * signal_db and snr_db of *out. */
static bool decode(int pci, int nrb, int pss_phase, int64_t phase_time, double carrier_hz, bool mib_only,
                   struct lte_result *out)
{
    out->signal_db = out->snr_db = NAN;
    if (sib_begin(pci, nrb, s31_radio_scratch()) != 0) {
        lte_log(LTE_LOG_ERROR, "decoder: out of memory (free: %u internal, %u PSRAM)",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        return false;
    }
    sib_expect(carrier_hz, phase_time, (float)(board_ppm * carrier_hz));
    lte_log(mib_only ? LTE_LOG_DEBUG : LTE_LOG_INFO, "%s PCI %d...", mib_only ? "measuring" : "reading", pci);
    const bool recording = !mib_only && dump_wanted && dump_reset();
    if (!mib_only && dump_wanted && !recording) lte_log(LTE_LOG_WARNING, "capture dump: out of PSRAM");
    const int64_t t0 = esp_timer_get_time();
    bool done = false;
    int64_t worst = 0;
    while (!done && !halt()) {
        const int seconds = (int)((esp_timer_get_time() - t0) / 1000000);
        if (seconds >= (mib_only ? measure_timeout_s : sib_get()->ports ? DECODE_ALL_S : DECODE_MIB_S)) break;
        vTaskDelay(1); /* a burst can take a second to process: let the idle task in */
        int offset;
        const int64_t at = sib_next(esp_timer_get_time(), pss_phase, &offset);
        while (esp_timer_get_time() < at) {}
        const int64_t called = esp_timer_get_time();
        unsigned us;
        const uint32_t *w = s31_radio_capture(20, &us);
        if (!w) continue;
        if (recording) dump_add(w, SCAN_RAW_MAX, offset, called);
        const int64_t before = esp_timer_get_time();
        const enum sib_event ev = sib_feed(w, SCAN_RAW_MAX, offset, called);
        const int64_t spent = esp_timer_get_time() - before;
        if (spent > worst) worst = spent;
        if (ev == SIB_GOT_MIB) {
            board_ppm = (float)(sib_get()->cfo_hz / carrier_hz);
            lte_log(LTE_LOG_DEBUG, "MIB: %d resource blocks, %d antenna ports", sib_get()->nrb, sib_get()->ports);
        }
        done = ev == (mib_only ? SIB_GOT_MIB : SIB_GOT_SIB1);
    }
    const struct sib_info *s = sib_get();
    if (done && !halt()) measure(pci, pss_phase, out);
    if (!done && mib_only && !halt())
        lte_log(LTE_LOG_DEBUG, "PCI %d: signal not measured (MIB not read in %d s)", pci, measure_timeout_s);
    if (!done && !mib_only)
        lte_log(LTE_LOG_INFO, "gave up on PCI %d: %d captures, %d SIB1 occasions, MIB %s", pci, s->captures, s->sib_captures,
                 s->ports ? "read" : "not read");
    lte_log(LTE_LOG_DEBUG, "carrier offset %+d Hz, longest burst processing %d ms", (int)s->cfo_hz,
             (int)(worst / 1000));
    if (recording) {
        /* Without the MIB there is little to learn from it: wait for a better one. */
        if (!done && !halt() && s->ports) {
            lte_log(LTE_LOG_WARNING, "capture dump of PCI %d: needs logger baud_rate 921600, do not reset", pci);
            vTaskDelay(pdMS_TO_TICKS(500)); /* let the log out first */
            dump_print(pci, nrb, halt);
            dump_wanted = false;
        } else {
            dump_free();
        }
    }
    scan_dsp_init(s31_radio_scratch()); /* the decoder borrowed the scan's work memory */
    return done;
}

static uint8_t tries[LTE_MAX_CARRIERS][504]; /* 2: not to be read again */
/* Passes over a carrier since one of its cells was last reported. From HUNT_AFTER on, the search is as thorough
 * as on a carrier with nothing read: a weak cell, once read, would otherwise rarely show again. */
#define HUNT_AFTER 2
static uint8_t misses[LTE_MAX_CARRIERS];
/* One table for both, internal RAM is scarce. CONFIRMED: seen with its MIB since this boot. */
#define READ 1
#define CONFIRMED 2
static uint8_t read_ok[LTE_MAX_CARRIERS][504];
#define KNOWN_MAX 32
static struct lte_result *known; /* what was read, to publish again with a fresh measurement; in PSRAM */
static int known_n;

static struct lte_result *find_known(int c, int pci)
{
    for (int k = 0; k < known_n; k++)
        if (known[k].carrier == c && known[k].pci == pci) return &known[k];
    return NULL;
}

static bool remember(const struct lte_result *cell)
{
    if (!known) known = heap_caps_malloc(KNOWN_MAX * sizeof(*known), MALLOC_CAP_SPIRAM);
    if (!known || known_n >= KNOWN_MAX) return false;
    known[known_n++] = *cell;
    return true;
}

void lte_engine_set_board_error(float error) { board_ppm = error; }

void lte_engine_add_known(const struct lte_result *cell)
{
    if (cell->carrier < LTE_MAX_CARRIERS && cell->pci < 504 && !read_ok[cell->carrier][cell->pci] && remember(cell))
        read_ok[cell->carrier][cell->pci] = READ;
}

static bool any_read(int c)
{
    for (int pci = 0; pci < 504; pci++)
        if (read_ok[c][pci]) return true;
    return false;
}

/* The strongest narrow lines of this pass's spectrum: RF frequency and height over the surroundings. */
static void log_spurs(const char *name, unsigned lo_mhz)
{
    struct spur top[SPUR_TOP];
    const int n = spur_top(top);
    char line[128] = "";
    int at = 0;
    for (int i = 0; i < n && at < (int)sizeof(line) - 1; i++)
        at += snprintf(line + at, sizeof(line) - at, "%s%.3f MHz +%.1f dB", i ? ", " : "",
                       (double)(lo_mhz + top[i].offset_hz / 1.0e6f), (double)top[i].db);
    lte_log(LTE_LOG_DEBUG, "%s: lines %s", name, line);
}

static void scan_carrier(int c)
{
    static struct scan_table search, locked;
    /* The search only needs the carrier's middle 1.08 MHz: the LO goes 1.5 to 2 MHz under the carrier, so
     * that the DC spike and the receiver's low-frequency noise stay out of it. */
    const unsigned lo = (carriers[c].khz - 1500) / 1000;
    /* The decoder's LO: 20 MHz would not fit off centre, there it sits on the carrier. */
    const unsigned decode_lo = carriers[c].nrb == 100 ? carriers[c].khz / 1000 : lo;
    const float offset = (float)(int)(carriers[c].khz - lo * 1000) * 1000.0f;
    int best_us[3] = {0};
    int64_t phase_time[3] = {0};
    float power = 0;
    struct candidate cand[CANDIDATES];
    int candidates = 0;
    s31_radio_tune(lo);
    memset(&search, 0, sizeof(search));
    const bool spectrum = spur_reset();
    const int ok = collect(-1, offset, &search, best_us, &power, false, NULL);
    if (halt()) return;
    lte_log(LTE_LOG_DEBUG, "%s %u kHz: %d/%d captures, %.1f dBFS, PSS %.2f %.2f %.2f", carriers[c].name,
             (unsigned)carriers[c].khz, ok, BURSTS,
             ok ? 10.0f * log10f(power / ok / 262144.0f + 1e-12f) : 0.0f, search.pss_metric[0], search.pss_metric[1],
             search.pss_metric[2]);
    if (spectrum && ok) log_spurs(carriers[c].name, lo);
    /* While no cell has shown in the usual way, the locked captures are also kept for the second look. */
    struct deep *deep = NULL;
    int plain = 0;
    /* A carrier with no cell read yet gets every chance: aim at its best signal even below the threshold,
     * average all three roots, and try one candidate after the other. */
    const bool unread = !any_read(c);
    const bool hunt = unread || misses[c] >= HUNT_AFTER;
    if (misses[c] < HUNT_AFTER) misses[c]++; /* cleared below when a cell is reported */
    int faint = -1;
    if (hunt && search.pss_metric[0] < LOCK_MIN_PSS && search.pss_metric[1] < LOCK_MIN_PSS &&
        search.pss_metric[2] < LOCK_MIN_PSS) {
        for (int r = 0; r < 3; r++)
            if (search.pss_metric[r] > 0 && (faint < 0 || search.pss_metric[r] > search.pss_metric[faint])) faint = r;
    }
    for (int r = 0; r < 3 && !halt(); r++) {
        if (search.pss_metric[r] < LOCK_MIN_PSS && r != faint) continue;
        int locked_us[3] = {best_us[0], best_us[1], best_us[2]};
        float unused_power = 0;
        memset(&locked, 0, sizeof(locked));
        const bool record = search_dump_wanted && !search_dumped[c] && dump_reset();
        if (!plain && !deep) deep = heap_caps_malloc(sizeof(*deep), MALLOC_CAP_SPIRAM);
        const bool deeper = !plain && deep;
        if (deeper) {
            deep_reset(deep);
            deep->pause = breathe;
        }
        collect((best_us[r] - LOCK_PSS_AT_US + 5000) % 5000, offset, &locked, locked_us, &unused_power, record,
                deeper ? deep : NULL);
        best_us[r] = locked_us[r];
        phase_time[r] = peak_time[r];
        struct scan_combined found[3];
        const int n = scan_combined_cells(&locked, r, found, 3);
        for (int k = 0; k < n; k++) {
            lte_log(LTE_LOG_DEBUG, "%s: PCI %d, SSS %.3f (floor %.3f)", carriers[c].name, found[k].pci, found[k].score,
                     found[k].floor);
            add_candidate(cand, &candidates, found[k].pci, r, found[k].score);
            plain++;
        }
        /* Averaging: for this root, and on an unread carrier for those that will not be aimed at themselves
         * (cells of one site share their timing). */
        for (int q = 0; q < 3 && !n && deeper && !halt(); q++) {
            if (q != r && (!hunt || search.pss_metric[q] >= LOCK_MIN_PSS)) continue;
            struct deep_hit hit;
            if (!deep_find(deep, q, &hit)) continue;
            lte_log(LTE_LOG_DEBUG, "%s: PCI %d found by averaging (%.1f, next %.1f)", carriers[c].name, hit.pci,
                     hit.score, hit.second);
            /* Below zero: behind every cell found the usual way, the clearest of these first. */
            add_candidate(cand, &candidates, hit.pci, q, -hit.second / hit.score);
            best_us[q] = hit.start_us;
            phase_time[q] = hit.time_us;
            board_ppm = hit.cfo_hz / (carriers[c].khz * 1000.0f);
        }
        if (!record) continue;
        if (n || halt()) {
            dump_free();
            continue;
        }
        lte_log(LTE_LOG_WARNING, "capture dump of the %s search (root %d, LO %u MHz): needs logger baud_rate 921600",
                 carriers[c].name, r, lo);
        vTaskDelay(pdMS_TO_TICKS(500)); /* let the log out first */
        dump_print(-1, carriers[c].nrb, halt);
        search_dumped[c] = true;
    }
    heap_caps_free(deep);
    lte_log(LTE_LOG_DEBUG, "memory: %u bytes of internal RAM free, %u of the scan task's stack never used",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)uxTaskGetStackHighWaterMark(NULL));
    /* Strongest first. One cell per pass, but an unread carrier goes on until one is read. */
    int read_now = -1;
    for (int k = 0; k < candidates && !halt(); k++) {
        const int pci = cand[k].pci;
        if (read_ok[c][pci] || tries[c][pci] >= 2) continue;
        s31_radio_tune(decode_lo);
        const int r = cand[k].root;
        struct lte_result out = {.carrier = (uint8_t)c, .pci = (uint16_t)pci,
                                 .score = cand[k].score > 0 ? cand[k].score : 0};
        if (decode(pci, carriers[c].nrb, best_us[r], phase_time[r], carriers[c].khz * 1000.0, false, &out)) {
            const struct sib_info *s = sib_get();
            out.tac = (uint16_t)s->tac, out.cell_id = s->cell_id, out.cfo_hz = s->cfo_hz;
            memcpy(out.mcc, s->mcc[0], 4);
            memcpy(out.mnc, s->mnc[0], 4);
            read_ok[c][pci] = READ | CONFIRMED;
            read_now = pci;
            remember(&out);
            misses[c] = 0;
            lte_log(LTE_LOG_INFO, "%s PCI %d: %s-%s TAC %u cell %u", carriers[c].name, pci, out.mcc, out.mnc,
                     (unsigned)out.tac, (unsigned)out.cell_id);
            if (!atomic_load(&rescan_asked)) xQueueSend(results, &out, 0);
        } else if (!halt()) {
            tries[c][pci]++;
            if (unread) continue;
        }
        break;
    }
    /* The strongest cell of this pass, if it was already known: measure it again and report it, so that the
     * carrier's entities show what is received now. */
    for (int k = 0; k < candidates && !halt(); k++) {
        const int pci = cand[k].pci;
        if (!read_ok[c][pci]) continue;
        struct lte_result *cell = find_known(c, pci);
        if (!cell) break;
        if (pci == read_now) break;
        s31_radio_tune(decode_lo);
        const int r = cand[k].root;
        struct lte_result out = *cell;
        out.score = cand[k].score > 0 ? cand[k].score : 0;
        const bool mib = decode(pci, carriers[c].nrb, best_us[r], phase_time[r], carriers[c].khz * 1000.0, true, &out);
        /* A cell only remembered from an earlier boot is reported once its MIB has confirmed it. */
        if (halt() || (!mib && isnan(cell->signal_db) && !(read_ok[c][pci] & CONFIRMED))) break;
        if (mib) out.cfo_hz = sib_get()->cfo_hz;
        if (isnan(out.signal_db)) out.signal_db = cell->signal_db, out.snr_db = cell->snr_db;
        read_ok[c][pci] |= CONFIRMED;
        *cell = out;
        misses[c] = 0;
        xQueueSend(results, &out, 0);
        break;
    }
}

/* Sleep while there is nothing to do, watching for requests. */
static void idle(uint32_t ms)
{
    const int64_t until = esp_timer_get_time() + (int64_t)ms * 1000;
    while (esp_timer_get_time() < until && !halt()) vTaskDelay(pdMS_TO_TICKS(100));
}

static void task(void *arg)
{
    (void)arg;
    bool tested = false;
    int64_t forgiven = esp_timer_get_time();
    int c = 0;
    vTaskDelay(pdMS_TO_TICKS(5000)); /* let the network come up first */
    for (;;) {
        if (atomic_load(&suspended)) {
            s31_radio_close();
            xSemaphoreGive(released);
            while (atomic_load(&suspended)) vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (atomic_exchange(&rescan_asked, false)) {
            memset(tries, 0, sizeof(tries));
            memset(read_ok, 0, sizeof(read_ok));
            memset(misses, 0, sizeof(misses));
            known_n = 0;
            c = 0;
        }
        if (!atomic_load(&enabled)) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (!s31_radio_open()) {
            lte_log(LTE_LOG_ERROR, "radio not available");
            idle(10000);
            continue;
        }
        if (!tested) {
            if (scan_dsp_init(s31_radio_scratch()) != 0) {
                lte_log(LTE_LOG_ERROR, "scan: out of memory");
                idle(10000);
                continue;
            }
            selftest();
            tested = true;
        }
        if (esp_timer_get_time() - forgiven >= (int64_t)retry_interval_ms * 1000) {
            memset(tries, 0, sizeof(tries));
            forgiven = esp_timer_get_time();
        }
        scan_carrier(c);
        if (halt()) continue;
        if (++c >= n_carriers) {
            c = 0;
            idle(scan_interval_ms);
        }
    }
}

bool lte_engine_start(const struct lte_carrier_config *cfg, int n, uint32_t scan_ms, uint32_t retry_ms)
{
    if (results || n < 1 || n > LTE_MAX_CARRIERS) return false;
    memcpy(carriers, cfg, n * sizeof(*cfg));
    n_carriers = n, scan_interval_ms = scan_ms, retry_interval_ms = retry_ms;
    memset(misses, HUNT_AFTER, sizeof(misses)); /* nothing seen yet */
    results = xQueueCreate(16, sizeof(struct lte_result));
    released = xSemaphoreCreateBinary();
    if (!results || !released) return false;
    return xTaskCreatePinnedToCore(task, "lte_scan", 16384, NULL, 1, NULL, 0) == pdPASS;
}

bool lte_engine_poll(struct lte_result *out) { return results && xQueueReceive(results, out, 0) == pdTRUE; }

void lte_engine_set_enabled(bool on) { atomic_store(&enabled, on); }

bool lte_engine_suspend(uint32_t timeout_ms)
{
    if (!released) return true;
    if (atomic_exchange(&suspended, true)) return true;
    return xSemaphoreTake(released, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void lte_engine_resume(void)
{
    if (released) xSemaphoreTake(released, 0);
    atomic_store(&suspended, false);
}

void lte_engine_rescan(void)
{
    atomic_store(&rescan_asked, true);
    if (results) xQueueReset(results);
}
