# vebus

Native ESPHome component (ESP32, ESP-IDF) for the Victron **VE.Bus** (MultiPlus / MultiPlus-II).

> **Warning.** VE.Bus is proprietary. Victron only supports access through an MK3 interface or a
> GX device. A badly adapted transceiver may switch the inverter off. Do first tests on a unit
> that powers nothing important. Use at your own risk.

> **Status: phase 1, listen-only, not yet tested on real hardware.**

## What it does

- Receives VE.Bus frames (RS485, 256000 baud, 8N1) and checks their checksum
- Decodes the broadcast frames `0x41` (LEDs, AC input current limits) and `0x80` (DC current, temperature)
- Never transmits: TX is not connected to the UART and is held high, `flow_control_pin` (DE) is held low

VE.Bus is **not** CAN: an MCP2515 / MCP2518FD cannot be used here.

## Hardware: isolated RS485 transceiver

Requirements:

- at least 500 kbps (VE.Bus runs at 256000 baud)
- isolated, including the supply of the bus side
- 3.3 V logic
- driver enable (DE) and receiver enable (/RE) accessible
- high impedance on the bus: **no 120 ohm termination, no bias resistors**, no common mode choke,
  no capacitors on A/B

Cheap "isolated RS485" modules often fit a termination and bias resistors, or switch direction
automatically with a pull-up/pull-down network on A/B: check before connecting.

Suitable chips are the ADM2587E (500 kbps, integrated isolated DC-DC) or the ADM2483 (500 kbps,
needs a separate isolated supply for the bus side).

### Wiring (half duplex transceiver)

| Transceiver | ESP32 | Option |
|-------------|-------|--------|
| DI / TxD | GPIO22 | `tx_pin` |
| RO / RxD | GPIO21 | `rx_pin` |
| DE and /RE tied together | GPIO17 | `flow_control_pin` |
| VCC, GND (logic side) | 3V3, GND | |

A, B and the isolated ground go to VE.Bus. Do not connect the logic ground to the bus ground.

### Is `flow_control_pin` mandatory?

No. DE must never float or be high while listening, so either:

- wire DE and /RE to a GPIO and set `flow_control_pin` (driven low in listen-only mode), and add a
  10 kohm pull-down on this line because the GPIO floats during boot; or
- tie DE and /RE to GND and omit `flow_control_pin`. The transceiver then cannot transmit at all.

Transmission, in a later phase, will need the GPIO.

### Example module (not tested)

[MikroE RS485 Isolator Click](https://www.mikroe.com/rs485-isolator-click) (MIKROE-2673, ADM2682E,
isolated signal and power):

- **remove the TERM jumper** (120 ohm, fitted by default)
- set VCC SEL to 3V3 (default)
- the receiver (A/B) and the driver (Y/Z) have separate terminals. For listen-only, connect VE.Bus
  to A/B only and leave Y/Z open. Half duplex needs A linked to Y and B linked to Z
- on the mikroBUS connector, /RE is the RST pin and DE is the CS pin
- check the schematic and measure the resistance between A and B (unpowered): it must not be low

### VE.Bus connector

**Check the RJ45 pinout with a multimeter before connecting.** Published pinouts disagree:

| Source | GND | A | B |
|--------|-----|---|---|
| pv-baxi | 3 | 4 | 5 |
| mkrasselt1 | 5 | 3 | 4 |

Pin 2 carries about 12 V according to pv-baxi.

## Configuration

See [test_vebus.yaml](test_vebus.yaml).

| Option | Default | Description |
|--------|---------|-------------|
| `tx_pin`, `rx_pin` | required | RS485 data pins |
| `flow_control_pin` | none | DE and /RE, driven low |
| `shutdown_pin` | none | transceiver /SHDN if any, driven high once the UART is ready |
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
