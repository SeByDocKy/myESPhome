/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ESP32-S31 receive-only capture, taken from ESP-SDR's burst receiver: the serial protocol, spectrum and
 * diagnostics are removed. Nothing here transmits. */
#include <assert.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "s31_radio.h"
#include "esp_wifi.h"
#include "lte_log.h"
#include "esp_rom_sys.h"
#include "soc/soc.h"
#include "soc/hp_system_reg.h"
#include "esp_ipc_isr.h"
#include "esp_cpu.h"
#include "esp_phy_cert_test.h"
#include "heap_memory_layout.h"


/* RF ownership covers complete 128 KiB groups. Continuous spectra alternate
 * both groups; snapshots use the upper group. Exclude them from the heap and
 * enforce the same boundary for static sections in sram_guard.ld. */
SOC_RESERVE_MEMORY_REGION(0x2f040000, 0x2f07f170, s31_rf_dump);
#define DUMP_CTRL      0x20109004u
#define DUMP_MODE      0x20109008u
#define DUMP_MAC       0x2010900cu
#define DUMP_BYTES     0x20109018u
#define RX_GAIN        0x2010702cu
#define CAPACITY       26624u
#define MAX_SAMPLES    16380u
#define SETTLE_SAMPLES 256u
#define SENTINEL       0xa55aa55au
_Static_assert((MAX_SAMPLES + SETTLE_SAMPLES) < CAPACITY, "S31 dump stop margin");
_Static_assert(MAX_SAMPLES * 4 <= 0x10000, "S31 packing buffer fits lower guard");
_Static_assert(0x2f060000u + (CAPACITY + 4) * 4 <= 0x2f07afb0u, "S31 dump excludes ROM memory");
static uint32_t *const samples = (void *)0x2f050000;
static volatile uint32_t *const dump = (void *)0x2f060000;
static portMUX_TYPE dump_mux = portMUX_INITIALIZER_UNLOCKED;
static unsigned frequency_mhz = 2412;
static unsigned reset_ctrl;
static unsigned gain_max, gain_code = 40;
static bool hardware_agc = true;
static unsigned gain_init, gain_threshold;
static bool opened;
extern void phy_pbus_workmode(void);
extern void phy_pbus_xpd_rx_on(int);
extern void phy_pbus_xpd_tx_off(void);
extern void phy_set_rxclk_en(int);
extern void phy_chip_set_chan(unsigned, unsigned);
extern void phy_set_freq(unsigned, int);
#include "tuning.h"
extern void phy_loopback_mode_en(unsigned);
extern void phy_bb_bss_cbw40_dig(unsigned);
extern void phy_bb_cbw_chan_cfg(unsigned);
extern void phy_wifi_fbw_sel(unsigned);
extern void phy_force_rx_gain(unsigned, unsigned);
extern void phy_rfrx_sat_rst(unsigned);
extern void phy_pbus_debugmode(void);
extern void phy_set_txclk_en(unsigned);
extern void phy_set_rx_gain_table(unsigned, unsigned);
extern unsigned char phy_param[];
extern void burst_gain_mirror(int);
static void prepare_rx(void) {
    if (rx_recalibration_stale()) s31_tune(frequency_mhz);
    phy_pbus_workmode();
    phy_pbus_xpd_tx_off();
    phy_pbus_xpd_rx_on(1);
    phy_set_rxclk_en(1);
    /* PBUS work-mode setup releases forced RX gain. Restore the requested
     * mode after it, including when starting an IQ capture or spectrum run. */
    phy_rfrx_sat_rst(hardware_agc);
    phy_force_rx_gain(!hardware_agc, hardware_agc ? 0 : gain_code);
}

/* No PHY/I2C, allocation, logging or scheduler calls inside the open gate.
 * The writer uses continuous aperture mode even for snapshots: the vendor's
 * finite test mode writes at TCM offset zero, overlapping the application.
 * Stop before the first wrap, retaining 256 initial samples for settling.
 * The remaining >9K words give ample margin for MMIO stop latency. */
static void IRAM_ATTR dump_init(void) {
    esp_ipc_isr_stall_other_cpu();
    taskENTER_CRITICAL(&dump_mux);
    REG_WRITE(HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG, 0xff000000u);
    __asm__ volatile("fence" ::: "memory");
    REG_CLR_BIT(0x201008cc, 0x00780000);
    REG_WRITE(0x201070b8, (REG_READ(0x201070b8) & ~7u) | 1u);
    REG_SET_BIT(0x20100800, BIT(2));
    REG_WRITE(0x20109c04, UINT32_MAX);
    REG_CLR_BIT(DUMP_MAC, BIT(31));
    REG_SET_BIT(HP_SYSTEM_TCM_RAM_PWR_CTRL0_REG, HP_SYSTEM_REG_HP_SYSTEM_TCM_CLK_FORCE_ON);
    REG_SET_BIT(0x20109c04, BIT(31) | BIT(21));
    REG_SET_BIT(0x20109c08, BIT(31));
    REG_SET_BIT(0x20109c14, 0xe400);
    REG_WRITE(0x20109c0c, (REG_READ(0x20109c0c) & ~0xff00f000u) | 0x44004000u);
    REG_SET_BIT(0x20109c10, BIT(31));
    REG_CLR_BIT(0x20109c10, BIT(31));
    /* Preserve implementation-specific reset fields (observed 0x03c00000).
     * Clearing them stalls the writer, even with all dump clocks enabled. */
    reset_ctrl = REG_READ(DUMP_CTRL);
    REG_SET_BIT(0x20100800, 4);
    REG_WRITE(DUMP_MODE, (REG_READ(DUMP_MODE) & ~0x01fe0000u) | (3 << 17));
    REG_WRITE(DUMP_BYTES,
              (REG_READ(DUMP_BYTES) & ~0xffffffu) | 24 | (25 << 6) | (26 << 12) | (27 << 18) | BIT(24));
    REG_WRITE(DUMP_CTRL, (reset_ctrl & ~0x803fffffu) | CAPACITY | BIT(17) | BIT(18));
    REG_WRITE(DUMP_CTRL, (reset_ctrl & ~0x803fffffu) | CAPACITY | BIT(17));
    REG_WRITE(HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG, 0);
    __asm__ volatile("fence" ::: "memory");
    taskEXIT_CRITICAL(&dump_mux);
    esp_ipc_isr_release_other_cpu();
}

static unsigned IRAM_ATTR acquire(unsigned n, unsigned divider, unsigned *end) {
    esp_ipc_isr_stall_other_cpu();
    taskENTER_CRITICAL(&dump_mux);
    REG_WRITE(HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG, 0xff000000u);
    __asm__ volatile("fence" ::: "memory");
    REG_WRITE(DUMP_MODE, (REG_READ(DUMP_MODE) & ~0x01fe0000u) | (divider << 21) | (3u << 17));
    REG_WRITE(DUMP_CTRL, (reset_ctrl & ~0x803fffffu) | CAPACITY | BIT(17) | BIT(18));
    REG_WRITE(DUMP_CTRL, (reset_ctrl & ~0x803fffffu) | CAPACITY | BIT(17));
    unsigned start = esp_cpu_get_cycle_count();
    REG_SET_BIT(DUMP_CTRL, BIT(31));
    REG_SET_BIT(DUMP_CTRL, BIT(19));
    REG_CLR_BIT(DUMP_CTRL, BIT(19));
    unsigned current = 0;
    while (current < n + SETTLE_SAMPLES && esp_cpu_get_cycle_count() - start < 3000000u) {
        current = REG_READ(DUMP_MODE) & 0x1ffffu;
    }
    unsigned elapsed = esp_cpu_get_cycle_count() - start;
    bool done = current >= n + SETTLE_SAMPLES && current < CAPACITY;
    *end = current;
    REG_CLR_BIT(DUMP_CTRL, BIT(31));
    REG_WRITE(HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG, 0);
    __asm__ volatile("fence" ::: "memory");
    taskEXIT_CRITICAL(&dump_mux);
    esp_ipc_isr_release_other_cpu();
    return done ? elapsed : 0;
}

static bool acquire_iq(unsigned n, unsigned divider, unsigned *capture_us) {
    REG_CLR_BIT(DUMP_CTRL, BIT(31));
    for (unsigned j = 0; j < CAPACITY; j++) dump[j] = SENTINEL;
    for (unsigned j = 0; j < 4; j++) dump[CAPACITY + j] = SENTINEL;
    prepare_rx();
    unsigned end = 0;
    unsigned cycles = acquire(n, divider, &end);
    if (!cycles || end >= CAPACITY || dump[CAPACITY] != SENTINEL) {
        lte_log(LTE_LOG_WARNING, "capture timeout");
        return false;
    }
    for (unsigned j = 0; j < 4; j++)
        if (dump[CAPACITY + j] != SENTINEL) {
            lte_log(LTE_LOG_WARNING, "capture overrun");
            return false;
        }
    for (unsigned j = 0; j < n; j++) {
        unsigned w = dump[SETTLE_SAMPLES + j];
        if (w == SENTINEL) {
            lte_log(LTE_LOG_WARNING, "capture memory %u", j);
            return false;
        }
        /* I-low/Q-high, like the shared wire layout. Swapping these lanes
         * mirrors RF frequencies in both raw I/Q and snapshot spectra. */
        samples[j] = w;
    }
    unsigned elapsed = cycles / CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    *capture_us = elapsed;
    return true;
}

static void apply_gain(void) {
    phy_pbus_debugmode();
    phy_pbus_xpd_rx_on(0);
    phy_set_rxclk_en(1);
    phy_set_txclk_en(1);
    burst_gain_mirror(hardware_agc ? -1 : (int)gain_code);
    phy_set_txclk_en(0);
    prepare_rx();
    phy_rfrx_sat_rst(hardware_agc);
    if (hardware_agc) {
        REG_WRITE(0x20107094, gain_init);
        REG_WRITE(0x2010713c, gain_threshold);
    } else {
        REG_WRITE(0x20107094, (gain_init & ~0x1fcu) | (gain_code << 2));
        REG_WRITE(0x2010713c, (gain_threshold & ~0x01fc0000u) | (gain_code << 18));
    }
    phy_force_rx_gain(!hardware_agc, hardware_agc ? 0 : gain_code);
}

/* index < 0: back to the hardware AGC */
void s31_radio_set_gain(int index) {
    hardware_agc = index < 0;
    if (index >= 0) gain_code = opened && (unsigned)index > gain_max ? gain_max : (unsigned)index;
    if (opened) apply_gain();
}

void s31_radio_tune(unsigned mhz) {
    frequency_mhz = mhz;
    phy_set_txclk_en(1);
    burst_gain_mirror(-1);
    phy_set_txclk_en(0);
    REG_WRITE(0x20107094, gain_init);
    REG_WRITE(0x2010713c, gain_threshold);
    s31_tune(mhz);
    gain_init = REG_READ(0x20107094);
    gain_threshold = REG_READ(0x2010713c);
    gain_max = (REG_READ(RX_GAIN) >> 8) & 127;
    if (gain_code > gain_max) gain_code = gain_max;
    prepare_rx();
    apply_gain();
}
uint32_t *s31_radio_buffer(void) { return samples; }
void *s31_radio_scratch(void) { return (void *)0x2f040000; }
const uint32_t *s31_radio_capture(int msps, unsigned *us) {
    return acquire_iq(MAX_SAMPLES, msps == 40 ? 1 : 3 /* 20 MS/s */, us) ? samples : NULL;
}


bool s31_radio_open(void) {
    if (opened) return true;
    wifi_mode_t mode;
    esp_wifi_power_domain_on();
    esp_phy_rftest_config(1);
    if (esp_wifi_get_mode(&mode) == ESP_ERR_WIFI_NOT_INIT) {
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        /* Nothing is received as Wi-Fi: the driver is only there to power the radio. Its default 10 receive
         * buffers, about 1.6 KB of DMA capable RAM each, do not always fit beside the capture memory. */
        cfg.static_rx_buf_num = 4;
        cfg.ampdu_rx_enable = 0;
        if (esp_wifi_init(&cfg) != ESP_OK) return false;
        esp_wifi_set_storage(WIFI_STORAGE_RAM);
    }
    if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK || esp_wifi_start() != ESP_OK) return false;
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);
    s31_tune(frequency_mhz);
    phy_loopback_mode_en(0);
    phy_bb_bss_cbw40_dig(0);
    phy_bb_cbw_chan_cfg(0);
    phy_wifi_fbw_sel(0);
    prepare_rx();
    phy_pbus_debugmode();
    dump_init();
    prepare_rx();
    *(volatile unsigned *)(phy_param + 164) &= ~0x200u;
    phy_set_rx_gain_table(frequency_mhz, 0);
    gain_init = REG_READ(0x20107094);
    gain_threshold = REG_READ(0x2010713c);
    gain_max = (REG_READ(RX_GAIN) >> 8) & 127;
    assert(gain_max < 80);
    apply_gain();
    opened = true;
    return true;
}

void s31_radio_close(void) {
    if (!opened) return;
    opened = false;
    esp_wifi_set_promiscuous(false);
    phy_force_rx_gain(0, 0);
    phy_pbus_workmode();
    esp_wifi_stop();
}
