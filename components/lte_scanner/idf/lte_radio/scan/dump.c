/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Lines on the console, each starting with "LTEDUMP":
 *   B <pci, -1 for a cell search> <resource blocks> <captures>
 *   C <capture> <offset_us> <t_us> <bytes> <CRC-32>
 *   D <capture> <line> <base64>
 *   E
 * A capture is its 20 bit words (I, Q) packed two in five bytes, least significant first. They are printed
 * with printf(), not through the logger, which would drop lines. */
#include <inttypes.h>
#include <stdio.h>

#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "dump.h"

#define WORDS_MAX 16380
#define CAPTURE_BYTES (WORDS_MAX / 2 * 5)
#define LINE_BYTES 96

struct kept {
    int offset_us, bytes;
    int64_t t_us;
    uint8_t data[CAPTURE_BYTES];
};

static struct kept *store;
static int n_kept;

bool dump_reset(void)
{
    n_kept = 0;
    if (!store) store = heap_caps_malloc(DUMP_CAPTURES * sizeof(*store), MALLOC_CAP_SPIRAM);
    return store != NULL;
}

void dump_free(void)
{
    heap_caps_free(store);
    store = NULL;
    n_kept = 0;
}

void dump_add(const uint32_t *words, int n, int offset_us, int64_t t_us)
{
    if (!store || n_kept >= DUMP_CAPTURES || n > WORDS_MAX) return;
    struct kept *k = &store[n_kept++];
    uint8_t *p = k->data;
    for (int i = 0; i + 1 < n; i += 2) {
        const uint32_t a = words[i] & 0xfffff, b = words[i + 1] & 0xfffff;
        *p++ = (uint8_t)a;
        *p++ = (uint8_t)(a >> 8);
        *p++ = (uint8_t)((a >> 16) | (b << 4));
        *p++ = (uint8_t)(b >> 4);
        *p++ = (uint8_t)(b >> 12);
    }
    k->bytes = (int)(p - k->data);
    k->offset_us = offset_us;
    k->t_us = t_us;
}

static void base64(const uint8_t *in, int n, char *out)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) |
                           (i + 2 < n ? (uint32_t)in[i + 2] : 0);
        *out++ = digits[v >> 18];
        *out++ = digits[(v >> 12) & 63];
        *out++ = i + 1 < n ? digits[(v >> 6) & 63] : '=';
        *out++ = i + 2 < n ? digits[v & 63] : '=';
    }
    *out = '\0';
}

void dump_print(int pci, int nrb, bool (*stop)(void))
{
    if (!store) return;
    printf("\nLTEDUMP B %d %d %d\n", pci, nrb, n_kept);
    for (int c = 0; c < n_kept && !stop(); c++) {
        const struct kept *k = &store[c];
        printf("LTEDUMP C %d %d %" PRId64 " %d %08" PRIx32 "\n", c, k->offset_us, k->t_us, k->bytes,
               esp_rom_crc32_le(0, k->data, (uint32_t)k->bytes));
        for (int at = 0, line = 0; at < k->bytes && !stop(); at += LINE_BYTES, line++) {
            char text[LINE_BYTES / 3 * 4 + 1];
            const int n = k->bytes - at < LINE_BYTES ? k->bytes - at : LINE_BYTES;
            base64(k->data + at, n, text);
            printf("LTEDUMP D %d %d %s\n", c, line, text);
            fflush(stdout);
            vTaskDelay(1); /* let the idle task in, or the watchdog fires */
        }
    }
    printf("LTEDUMP E\n");
    fflush(stdout);
    dump_free();
}
