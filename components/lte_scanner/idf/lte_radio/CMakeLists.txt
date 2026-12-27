idf_component_register(
    SRCS "radio/radio.c" "radio/burst_gain_table.c" "radio/rx_recalibration.c" "radio/rx_calibration_state.c"
         "scan/scan_dsp.c" "scan/pss.c" "scan/sss.c" "scan/synth.c" "scan/sib.c" "scan/spur.c" "scan/dump.c"
         "scan/deep.c"
         "engine.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "radio" "scan"
    LDFRAGMENTS "linker.lf"
    REQUIRES esp_phy esp_wifi esp_timer esp_hw_support esp_rom heap log nvs_flash)

# All arithmetic: a burst's processing time sets how fast a cell is read.
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format)
set_source_files_properties(scan/sib.c PROPERTIES COMPILE_OPTIONS "-O3")

# The RF dump writes over the upper half of the SRAM: fail the link if static data reaches it.
target_link_options(${COMPONENT_LIB} INTERFACE
    "-T${CMAKE_CURRENT_LIST_DIR}/sram_guard.ld"
    "-Wl,--wrap=phy_write_gain_mem"
    "-Wl,--wrap=phy_set_channel_rfpll_freq"
    "-Wl,--wrap=phy_set_rx_gain_cal_dc_new")
