# lte_scanner

Receive-only LTE cell scanner for the **ESP32-S31**, as an ESPHome external component. It listens to LTE band 7
downlink carriers, decodes the MIB and SIB1 broadcast by the cells around, and reports who runs them and where they are.

**It never transmits.** It is not a modem: it gives no data connection.

> Status: experimental. The radio and decoding code has read SIB1s on an ESP32-S31-Function-CoreBoard-1 as a native
> ESP-IDF 6.1.1 firmware. The ESPHome component compiles, but has not yet been run on hardware.

## Requirements

- ESP32-S31 (tested board: ESP32-S31-Function-CoreBoard-1)
- ESPHome with ESP32-S31 support (ESP-IDF 6.1.1), `esp-idf` framework
- `psram:` and `cpu_frequency: 320MHz` (recommended)
- With RGMII Ethernet, `psram: speed: 250MHz`: at 200MHz the 125 MHz Ethernet clock cannot be generated

## Configuration

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [lte_scanner]

lte_scanner:
  id: lte
  scan_interval: 60s
  retry_interval: 30min
  carriers:
    - id: sfr
      frequency: 2627.5MHz
      bandwidth: 15MHz
```

See `test_lte_scanner_ethernet.yaml` for a complete example with the four French band 7 carriers.

| Option | Default | Description |
| --- | --- | --- |
| `carriers` | required | 1 to 8 carriers. |
| `carriers[].id` | required | Also used as the carrier name. Avoid C names such as `free`. |
| `carriers[].frequency` | required | Downlink centre frequency. |
| `carriers[].bandwidth` | required | `15MHz` or `20MHz`. |
| `scan_interval` | `60s` | Pause between two passes over all carriers. |
| `retry_interval` | `30min` | When cells that could not be read are tried again. |
| `detection_timeout` | `15min` | How long after its last detection a carrier's `detected` binary sensor turns off. |
| `remember_cells` | `true` | Keep the cells read in flash, to show them after a reboot without reading them again. |
| `on_cell` | none | Automation run when the cell shown by a carrier changes. |
| `dump_failed_read` | `false` | Diagnostic: print the captures of the first read that gets the MIB and not the SIB1. |
| `measurement_gain` | `60` | Receive gain (index into the radio's gain table, 0 to 79, not dB) used to measure signal strength. |
| `measurement_timeout` | `20s` | How long to wait for the MIB of an already known cell before giving up on measuring it (5s to 90s). A longer wait gives fewer missed measurements and a longer pass. |
| `dump_empty_search` | `false` | Diagnostic: print the captures of searches that lock on a signal but find no cell. |

A cell that has been read is not read again until the `rescan` button is pressed (or, with `remember_cells: false`, the
board restarts). One cell is read
per carrier and per pass, strongest first; a carrier with no cell read yet goes on to the next candidate after a
failed read.

## Signal strength and SNR

Both come from the cell's reference signals, right after its MIB. Each pass also measures again the strongest cell of a
carrier when it is already known, and publishes it: the carrier's entities then show the cell received best at that
moment. The receiver's automatic gain is replaced by the fixed `measurement_gain` for these few captures, so that levels
compare from one pass to the next. When a measurement fails (MIB not read within `measurement_timeout`, or too few usable captures), the log
says so and the entities keep their previous values. The log line `PCI ...: signal ... dB` also gives the share of
clipped samples: if it is not close to zero, lower `measurement_gain`.

## Remembered cells

With `remember_cells`, each cell read is saved to flash with the board's crystal offset. After a reboot, its SIB1 is not
read again: once the cell is detected and its MIB confirms it, its entities are published from the saved identity. Only
the physical cell identity is checked on air. If the board has moved, or an operator has changed its network, a
different cell with the same PCI would be shown with the old identity until the `rescan` button is pressed, which also
clears the flash.

## Freshness

The entities of a carrier keep their last values. `detected` and `last_seen_age` tell how old they are: a carrier is
seen when one of its cells is read, or detected again in a later pass. After two passes without that, the search of
the carrier becomes as thorough as on a carrier with nothing read, which makes these passes longer.

## Automation

`on_cell` runs when the cell shown by a carrier changes, including the first one after a boot. With two cells of
similar strength, it can go back and forth. Variables: `carrier` and `operator_code` (`std::string`, for example
`208-10`), `cell_id`, `previous_cell_id` (0 for the first), `tac`, `pci`.

```yaml
lte_scanner:
  on_cell:
    - if:
        condition:
          lambda: return previous_cell_id != 0;
        then:
          - logger.log:
              format: "%s changed cell"
              args: [carrier.c_str()]
```

## Weak cells

A search that locks on a signal but confirms no cell takes a second look: the synchronisation signal averaged over
the 40 locked captures, for a range of frequency offsets and clock drifts, then the cell identity summed at that
instant. It finds cells too weak to show in any single capture, at the cost of some seconds on such carriers
and about 1 MB of PSRAM while it runs. On a carrier with no cell read yet, the search also aims at a signal just
under the usual threshold and averages the three PCI groups, so a pass over such a carrier can take a few minutes. Finding a cell this way does not mean it can be read: reading its identity
needs a better signal.

## Sharing the radio with Wi-Fi

The scanner and the `wifi:` component use the same radio. Set `enable_on_boot: false` and:

- call `lte_scanner.suspend` **before** `wifi.enable`;
- call `lte_scanner.resume` **after** `wifi.disable`;
- call `lte_scanner.suspend` before an OTA update.

If Wi-Fi is found enabled, the scan suspends itself and logs a warning. With Wi-Fi only (no Ethernet), the scanner does
not scan.

## Entities

Carrier entities take `lte_scanner_id` and `carrier_id`, and show the last cell read on that carrier.

### Sensors

| Key | Description |
| --- | --- |
| `tracking_area_code` | TAC |
| `enb_id` | eNodeB identifier |
| `sector_id` | Sector within the eNodeB |
| `pci` | Physical cell identity |
| `signal_strength` | Power of the cell's reference signals, in dB relative to the receiver's full scale at `measurement_gain`. It is not dBm: use it to compare cells, antenna positions and changes over time on one board. |
| `snr` | Reference signal over noise and interference, in dB. It hardly depends on the gain as long as the gain is high enough; too low a gain lowers it. |
| `last_seen_age` | Minutes since a cell of the carrier was last read or detected (diagnostic). |
| `detection_score` | Cell detection score (diagnostic). It is not a signal strength. |
| `frequency_offset` | Carrier frequency offset in Hz measured while reading the cell (diagnostic). Updated each time a cell is read or measured. |

### Binary sensors

| Key | Description |
| --- | --- |
| `detected` | On while a cell of the carrier was seen within `detection_timeout`. |

### Text sensors

| Key | Description |
| --- | --- |
| `operator` | MCC-MNC, for example `208-10` |
| `cell_identity` | 28-bit cell identity (text, so that it is not rounded) |
| `cells` | All cells read since the last rescan (no `carrier_id` needed; cut at 255 characters) |

### Switches

| Key | Description |
| --- | --- |
| `scanning` | Start or stop the scan |

### Buttons

| Key | Description |
| --- | --- |
| `rescan` | Forget the cells read and failed, and start again |

## Limitations

- Band 7 carriers at 15 or 20 MHz are the tested cases.
- Cells are detected intermittently: a weak cell may take several passes, or never be read.
- Only the lower half of the internal SRAM is available to the application: keep the configuration small.

## Diagnostic: interference lines

At each pass the log gives, per carrier (DEBUG level), the four narrow lines that stand highest above the
spectrum around them, as RF frequency and height in dB:

```
sfr: lines 2625.000 MHz +19.6 dB, ...
```

A strong line that stays at the same frequency and appears only with some part of the configuration (for example
`ethernet:`) comes from the board itself, not from the network. Heights of a dB or two are ordinary noise.

## Diagnostic: captures of a failed read

`dump_failed_read: true` (default `false`) keeps in PSRAM the first 40 captures of each read (about 1.6 MB)
and, the first time after boot that a read gets the MIB and not the SIB1, prints them on the console so that the same decoder can be
run on them on a PC. If the PC reads the cell, the captures are sound and the fault is in the processing on
the chip; if it does not either, the captures themselves are bad.

The dump is about 2.7 MB of `LTEDUMP` lines, and the scan pauses while it is printed. It needs
`logger: baud_rate: 921600` (30 seconds): at 115200 baud it takes 4 minutes and the task watchdog reboots
the board before the end. It goes to the serial console only, not to the API. Save the log to a file:

```
esphome logs your_config.yaml --device COM4 | Tee-Object dump.txt   # PowerShell
esphome logs your_config.yaml --device /dev/ttyUSB0 | tee dump.txt  # Linux
```

`dump_empty_search: true` (default `false`) does the same for the cell search: when a search locks on a signal
(PSS 0.35 or more) and confirms no cell, its 40 captures are printed, once per carrier after each boot. The log
line before the dump gives the LO frequency they were taken with.

## License

ESPHome component: copyright (c) 2026 e-2-nomy.

This component is **not** under the MIT license: it derives from GPL and AGPL code. The radio capture is taken from
[ESP-SDR](https://github.com/ESPARGOS/esp-sdr), commit 3ab3b65 (GPL-3.0), and the cell search and decoding are
AGPL-3.0-or-later (see `LICENSE` and `idf/lte_radio/scan/LICENSE.AGPL-3.0`). The component as a whole is distributed
under the AGPL-3.0-or-later.
