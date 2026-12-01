# vebus

Native ESPHome component (ESP32, ESP-IDF) for the Victron **VE.Bus** (MultiPlus / MultiPlus-II).

> **Warning.** VE.Bus is proprietary. Victron only supports access through an MK3 interface or a
> GX device. This component can change the behaviour of a mains inverter/charger: a wrong frame, a
> badly adapted transceiver or a wrong sign may switch it off, charge or discharge the battery, or
> feed the grid. Do first tests on a unit that powers nothing important. Use at your own risk.

> **Status: written from public protocol descriptions, tested on a PC against a simulated unit,
> not yet tested on real hardware.**

## What it does

- Receives VE.Bus frames (RS485, 256000 baud, 8N1) and checks their checksum
- Decodes the broadcast frames `0x41` (LEDs, AC input current limits, switch register) and `0x80`
  (DC current, temperature)
- With `listen_only: true` (default) it never transmits: TX is disconnected from the UART and held
  high, `flow_control_pin` (DE) is held low
- With `listen_only: false` it reads AC/DC values, device state and firmware version, and can change
  the mode, the AC input current limit, the charge state and the ESS setpoint

VE.Bus is **not** CAN: an MCP2515 / MCP2518FD cannot be used here. Only one unit per VE.Bus is
handled (no parallel, split phase or three phase system). Several independent units are possible,
see [Two units on one ESP32](#two-units-on-one-esp32).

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
| DI / TxD | GPIO22 | `uart:` `tx_pin` |
| RO / RxD | GPIO21 | `uart:` `rx_pin` |
| DE and /RE tied together | GPIO17 | `uart:` `flow_control_pin` |
| VCC, GND (logic side) | 3V3, GND | |

A, B and the isolated ground go to VE.Bus. Do not connect the logic ground to the bus ground.

### Is `flow_control_pin` mandatory?

- `listen_only: true`: no. DE must never float or be high, so either wire DE and /RE to the GPIO set
  in `flow_control_pin`, or tie both to GND.
- `listen_only: false`: yes, unless the transceiver switches direction by itself. The UART raises it
  only while a frame is sent.

`flow_control_pin` is an option of the `uart:` block, which then runs in RS485 half duplex mode.

When it is wired to the GPIO, add a 10 kohm pull-down on this line: the GPIO floats during boot.

### Example module (not tested)

[MikroE RS485 Isolator Click](https://www.mikroe.com/rs485-isolator-click) (MIKROE-2673, ADM2682E,
isolated signal and power):

- **remove the TERM jumper** (120 ohm, fitted by default)
- set VCC SEL to 3V3 (default)
- the receiver (A/B) and the driver (Y/Z) have separate terminals. For listen-only, connect VE.Bus
  to A/B only and leave Y/Z open. To transmit (half duplex), link A to Y and B to Z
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

```yaml
uart:
  id: vebus_uart
  tx_pin: GPIO22
  rx_pin: GPIO21
  flow_control_pin: GPIO17
  baud_rate: 256000
  rx_buffer_size: 2048

vebus:
  uart_id: vebus_uart
  listen_only: true
```

### The `uart:` block

| Option | Requirement |
|--------|-------------|
| `rx_pin` | required |
| `tx_pin` | required with `listen_only: false` |
| `flow_control_pin` | DE and /RE, high only while sending |
| `baud_rate` | `256000` |
| `rx_buffer_size` | at least `1024`, `2048` recommended |
| `data_bits`, `parity`, `stop_bits` | 8N1 (default) |
| `debug` | not allowed, use `log_raw_frames` |

**This uart is reserved for vebus.** The hub does not read it from the ESPHome loop, which is too slow
for the transmit slot, but from its own task with the ESP-IDF driver. Do not use it from another
component (refused by the configuration check) or from a lambda (not checked).

The hub sets `rx_timeout` and `rx_full_threshold` itself: values given in `uart:` are overridden.

With `listen_only: true`, TX and DE are taken back from the UART when the hub starts. They can stay
declared in `uart:`.

### The `vebus:` block

| Option | Default | Description |
|--------|---------|-------------|
| `uart_id` | the only uart | uart reserved for VE.Bus |
| `shutdown_pin` | none | transceiver /SHDN if any, driven high once the UART is ready |
| `power_pin` | none | transceiver supply enable, driven high |
| `listen_only` | `true` | `true`: never transmit |
| `tx_delay` | `8ms` | delay between a sync frame and our frame (max 15 ms) |
| `ess_setpoint_timeout` | `60s` | 0 W is applied if the setpoint is not set again in time; `0s` disables |
| `invert_ess_setpoint` | `false` | flip the ESS setpoint sign |
| `invert_dc_current` | `false` | flip the sign of DC current, battery current and battery power |
| `log_raw_frames` | `false` | log frames in hex (sync frames excluded) |
| `update_interval` | `2s` | publication interval |

### Two units on one ESP32

For two **independent** units, each one needs its own VE.Bus, isolated transceiver and `uart:`, and a
`vebus:` instance. Do not link the two units together by VE.Bus. See
[test_vebus_dual.yaml](test_vebus_dual.yaml).

```yaml
vebus:
  - id: vebus_hub_1
    uart_id: vebus_uart_1
  - id: vebus_hub_2
    uart_id: vebus_uart_2
```

- every platform entry selects its unit with `vebus_id`
- all options and entities are per instance, `tx_enable` included
- an ESP32 has three UARTs and the logger usually takes one, which leaves two
- log messages start with the UART number
- the two buses are not synchronized: look for "Missed transmit slots" and `response_timeouts`

Validate one unit first. Two instances have not been tested on hardware.

## Entities

All entities are optional. The `TX` column tells whether the entity needs `listen_only: false`.
Only the values of the configured entities are requested from the unit.

### `sensor`

| Key | Unit | TX | Description |
|-----|------|----|-------------|
| `dc_current` | A | no | DC current of the unit |
| `temperature` | °C | no | temperature (see Known uncertainties) |
| `ac_input_limit_min` | A | no | lowest accepted AC input current limit |
| `ac_input_limit_max` | A | no | highest accepted AC input current limit |
| `ac_input_limit_actual` | A | no | AC input current limit in use |
| `frames_received` | | no | valid frames received (diagnostic) |
| `checksum_errors` | | no | frames with a bad checksum (diagnostic) |
| `response_timeouts` | | yes | requests left unanswered (diagnostic) |
| `ac_input_voltage` | V | yes | AC input voltage |
| `ac_input_current` | A | yes | AC input current |
| `ac_input_frequency` | Hz | yes | AC input frequency |
| `ac_input_power` | W | yes | AC input power |
| `ac_output_voltage` | V | yes | AC output voltage |
| `ac_output_current` | A | yes | AC output current |
| `ac_output_frequency` | Hz | yes | AC output frequency |
| `ac_output_power` | W | yes | AC output power |
| `battery_voltage` | V | yes | battery voltage |
| `battery_current` | A | yes | battery current |
| `battery_power` | W | yes | battery voltage x battery current |
| `battery_ripple_voltage` | V | yes | ripple voltage on the battery |
| `state_of_charge` | % | yes | state of charge computed by the unit |
| `inverter_power` | W | yes | power through the inverter/charger |

### `binary_sensor`

A blinking LED is reported as on.

| Key | TX | Description |
|-----|----|-------------|
| `sync` | no | VE.Bus sync frames are received |
| `mains_on` | no | "mains on" LED |
| `inverter_on` | no | "inverter on" LED |
| `bulk` | no | "bulk" LED |
| `absorption` | no | "absorption" LED |
| `float` | no | "float" LED |
| `overload` | no | "overload" LED |
| `low_battery` | no | "low battery" LED |
| `over_temperature` | no | "temperature" LED |
| `virtual_switch` | yes | state of the virtual switch |
| `ignore_ac_input` | yes | the unit ignores its AC input |
| `relay` | yes | state of the programmable relay |
| `ess_assistant` | yes | the ESS assistant was found in the unit |

### `text_sensor`

| Key | TX | Description |
|-----|----|-------------|
| `device_state` | yes | `down`, `startup`, `off`, `slave`, `invert_full`, `invert_half`, `invert_aes`, `power_assist`, `bypass`, `charge` (usually followed by `_init`, `_bulk`, `_absorption`, `_float`, `_storage`, `_repeated_absorption`, `_forced_absorption`, `_equalise` or `_bulk_stopped`) or `unknown` |
| `firmware_version` | yes | firmware version of the unit |

### `number`

| Key | Unit | TX | Default range (step) | Description |
|-----|------|----|----------------------|-------------|
| `ess_setpoint` | W | yes | -1000 to 1000 (10) | ESS setpoint, needs the ESS assistant |
| `ac_input_current_limit` | A | yes | 0 to 50 (0.1) | AC input current limit |

The range is changed with `min_value`, `max_value` and `step`.

### `select`

| Key | TX | Options | Description |
|-----|----|---------|-------------|
| `mode` | to change it | `on`, `charger_only`, `inverter_only`, `off` | operating mode; its state is also read in listen-only mode |

### `switch`

| Key | TX | Description |
|-----|----|-------------|
| `tx_enable` | yes | allows transmission (master switch) |
| `ess_disable_charge` | yes | forbids ESS charging, needs the ESS assistant |
| `ess_disable_feed_in` | yes | forbids ESS feed-in, needs the ESS assistant |

### `button`

| Key | TX | Description |
|-----|----|-------------|
| `force_absorption` | yes | force the charger to absorption |
| `force_float` | yes | force the charger to float |

Equalise is deliberately not exposed.

### Signs

- `ess_setpoint`: **positive = charge** (power taken from the AC input), **negative = feed back**.
  It is a setpoint of the AC input side, not the battery power.
- battery current and power: expected negative while discharging, positive while charging.
- `inverter_power`: positive from AC to DC, according to the Victron documentation.

### Safety behaviour

- With a `tx_enable` switch, nothing is sent until it is on. It is off at first boot, then restored.
  Without this switch, `listen_only: false` transmits from boot.
- The ESS setpoint is never restored. It is dropped when the bus goes silent or when `tx_enable` is
  turned off.
- The setpoint is written again every 5 s. If it is not set again within `ess_setpoint_timeout`, 0 W
  is applied. A Home Assistant automation must therefore set it regularly, even unchanged.
- Nothing is sent when the ESPHome main loop is stuck for 2 s (OTA update for example).
- Settings are written to RAM only, never to EEPROM.
- A frame which cannot be sent in time after a sync frame is not sent.

`number` limits are `min_value`, `max_value`, `step` (ESS default: -1000 to 1000 W).

### ESS

The ESS assistant must be installed in the unit (VEConfigure, with an MK3). Its RAM address is found
at start up; `ess_assistant` shows the result and setpoints are refused until it is found.

## First tests on real hardware

Do them in this order.

1. `listen_only: true`: `sync` turns on, `frames_received` increases, `checksum_errors` stays near 0,
   LEDs match the front panel. DC current must be negative while discharging.
2. `listen_only: false`, `tx_enable` on, without using any control: values appear,
   `response_timeouts` stays near 0. Compare them with VictronConnect, including every sign.
   If nothing answers, try another `tx_delay`, and look for "Missed transmit slots" in the log.
3. Controls, one at a time. After a `mode` change, check `ac_input_limit_actual`: the meaning of the
   extra bytes of this command is not documented (they are sent as zero, as pv-baxi does).
   Be careful with `off`: it is not verified that the unit can be woken up again from the bus.
4. ESS with a small setpoint (+/-100 W), and check the direction of the power flow.

Please send logs captured with `log_raw_frames: true`.

### Known uncertainties

- ESS setpoint sign and the time after which the unit drops a setpoint
- Sign of `battery_current` and `ac_input_power`
- Whether `ac_input_current_limit` (setting 6) has an effect when a remote panel overrules it
- `temperature`: the decoding taken from other projects is a single byte times 0.1, so it cannot
  exceed 25.5 °C
- `tx_delay`: published projects do not agree on the transmit timing

## Credits

Protocol knowledge from [pv-baxi/esp32ess](https://github.com/pv-baxi/esp32ess),
[mkrasselt1/ve.bus-library](https://github.com/mkrasselt1/ve.bus-library) and
[GitNik1/VEBus](https://github.com/GitNik1/VEBus), and Victron's
[MK2 protocol](https://www.victronenergy.com/upload/documents/Technical-Information-Interfacing-with-VE-Bus-products-MK2-Protocol-3-14.pdf)
and [ESS mode 2 and 3](https://www.victronenergy.com/live/ess:ess_mode_2_and_3) documents.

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
