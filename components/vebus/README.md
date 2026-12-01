# vebus

Native ESPHome component (ESP32, ESP-IDF) for the Victron **VE.Bus** (MultiPlus / MultiPlus-II).

> **Warning.** VE.Bus is proprietary. Victron only supports access through an MK3 interface or a
> GX device. A badly adapted transceiver may switch the inverter off. Do first tests on a unit
> that powers nothing important. Use at your own risk.

> **Status: phase 1, listen-only, not yet tested on real hardware.**

## What it does

- Receives VE.Bus frames (RS485, 256000 baud, 8N1) and checks their checksum
- Decodes the broadcast frames `0x41` (LEDs, AC input current limits) and `0x80` (DC current, temperature)
- Never transmits: TX is not connected to the UART and is held high

VE.Bus is **not** CAN: an MCP2515 / MCP2518FD cannot be used here.

## Hardware: LilyGo T-CAN485

| Signal | GPIO |
|--------|------|
| RS485 TX (DI) | 22 |
| RS485 RX (RO) | 21 |
| /RE | 17 |
| /SHDN | 19 |
| 5V enable | 16 |

Modifications (check the designators against the schematic of your board revision):

- remove C9 and C11 (100 pF on A and B)
- remove the common mode choke L2 and bridge both lines
- remove the 120 ohm termination (R6)

Sources disagree on the termination: pv-baxi requires a high impedance bus, mkrasselt1 keeps R6.

**Check the RJ45 pinout with a multimeter before connecting.** Published pinouts disagree:

| Source | GND | A | B |
|--------|-----|---|---|
| pv-baxi | 3 | 4 | 5 |
| mkrasselt1 | 5 | 3 | 4 |

Pin 2 carries about 12 V according to pv-baxi.

The MAX13487E receiver input resistance is 48 kohm minimum (datasheet), below the 100 kohm advised by
pv-baxi. mkrasselt1 reports using this board. For a dedicated PCB, prefer an isolated transceiver with
a higher input resistance and an explicit driver enable (DE) pin.

The board is not isolated: do not connect USB and VE.Bus at the same time. Flash once over USB,
then use OTA and Wi-Fi logs.

## Configuration

See [test_vebus.yaml](test_vebus.yaml).

| Option | Default | Description |
|--------|---------|-------------|
| `tx_pin`, `rx_pin` | required | RS485 data pins |
| `flow_control_pin` | none | /RE, driven low |
| `shutdown_pin` | none | /SHDN, driven high once the UART is ready |
| `power_pin` | none | transceiver supply enable, driven high |
| `listen_only` | `true` | only `true` is accepted for now |
| `log_raw_frames` | `false` | log received frames in hex (sync frames excluded) |
| `invert_dc_current` | `false` | flip the DC current sign |
| `update_interval` | `2s` | publication interval |

Sensors: `dc_current`, `temperature`, `ac_input_limit_min`, `ac_input_limit_max`,
`ac_input_limit_actual`, `frames_received`, `checksum_errors`.

Binary sensors: `sync`, `mains_on`, `inverter_on`, `bulk`, `absorption`, `float`, `overload`,
`low_battery`, `over_temperature`. A blinking LED is reported as on.

## To validate on real hardware

1. `sync` turns on and `frames_received` increases; `checksum_errors` stays near 0.
2. LEDs match the front panel.
3. DC current sign: it must be negative while discharging, otherwise set `invert_dc_current: true`.
4. Temperature: the decoding taken from other projects is a single byte times 0.1, so it cannot
   exceed 25.5 °C. Treat this sensor as unverified.
5. Please send a log captured with `log_raw_frames: true`, with the front panel state at that time.
   Not every frame may be printed: the log is rate limited.

## Credits

Protocol knowledge from [pv-baxi/esp32ess](https://github.com/pv-baxi/esp32ess),
[mkrasselt1/ve.bus-library](https://github.com/mkrasselt1/ve.bus-library) and
[GitNik1/VEBus](https://github.com/GitNik1/VEBus).

## License

MIT License

Copyright (c) 2026 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
