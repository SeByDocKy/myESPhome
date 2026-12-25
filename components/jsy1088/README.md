# jsy1088

Native ESPHome component for the **JSY1088** single-phase 2-channel DIN rail energy meter (Shenzhen Jiansiyan) over
**Modbus RTU** (RS485).

The hub sits on top of two ESPHome [`modbus_controller`](https://esphome.io/components/modbus_controller/)s: a
**fast** one for the measurements and a **slow** one for the registers that hardly change.

| Controller | Registers | Content |
|---|---|---|
| fast | 0x0040-0x0057 | measurements, alarms and relay state of both channels (one frame) |
| slow | 0x0000-0x0004 | model, versions, address / baud rate |
| slow | 0x0021-0x0034 | settings (only read when a setting entity is declared) |

## Wiring

Meter terminals `A` / `B` to an RS485 transceiver (MAX485 or auto-direction module) on an ESP32 UART. The meter needs
its own 12 V DC supply. Defaults: address 1, 9600 baud, 8N1.

## Configuration

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [jsy1088]

uart:
  id: uart_jsy1088
  tx_pin: GPIO17
  rx_pin: GPIO16
  baud_rate: 9600
  stop_bits: 1

modbus:
  id: modbus_jsy1088
  uart_id: uart_jsy1088
  # flow_control_pin: GPIO4       # RS485 transceiver with a DE/RE pin

modbus_controller:
  # Fast: measurements 0x0040-0x0057
  - id: jsy1088_fast
    modbus_id: modbus_jsy1088
    address: 0x01
    update_interval: 1s
  # Slow: system registers 0x0000-0x0004 and settings 0x0021-0x0034
  - id: jsy1088_slow
    modbus_id: modbus_jsy1088
    address: 0x01
    update_interval: 60s

jsy1088:
  id: jsy1088_0
  modbus_controller_id: jsy1088_fast
  slow_modbus_controller_id: jsy1088_slow

sensor:
  - platform: jsy1088
    jsy1088_id: jsy1088_0
    voltage1:
      name: ${name}_voltage1
    power1:
      name: ${name}_power1
```

A complete example is in [`test_jsy1088_default.yaml`](test_jsy1088_default.yaml).

| Hub option | Required | Description |
|---|---|---|
| `modbus_controller_id` | yes | Fast `modbus_controller` |
| `slow_modbus_controller_id` | no | Slow `modbus_controller`; without it the fast one polls everything |

## Entities

Every key is optional. `1/2` means one key per channel (`voltage1`, `voltage2`).

### Sensors

| Key | Register | Unit |
|---|---|---|
| `voltage1/2` | 0x0040 / 0x004C | V |
| `current1/2` | 0x0041-42 / 0x004D-4E | A |
| `power1/2` | 0x0043-44 / 0x004F-50 | W |
| `energy1/2` | 0x0045-46 / 0x0051-52 | kWh |
| `power_factor1/2` | 0x0047 / 0x0053 | - |
| `frequency1/2` | 0x0048 / 0x0054 | Hz |
| `temperature1/2` | 0x0049 / 0x0055 | °C |

### Text sensors

| Key | Register |
|---|---|
| `model` | 0x0000 |
| `hardware_version` | 0x0001 |
| `software_version` | 0x0002 |
| `protocol_version` | 0x0003 |

### Binary sensors

| Key | Register |
|---|---|
| `voltage_alarm1/2` | 0x004A / 0x0056, bit 0 |
| `current_alarm1/2` | 0x004A / 0x0056, bit 1 |
| `temperature_alarm1/2` | 0x004A / 0x0056, bit 2 |
| `status` | fast controller online |

### Numbers

| Key | Register | Unit |
|---|---|---|
| `voltage_ratio1/2` | 0x0023 / 0x002C | - |
| `current_ratio1/2` | 0x0024 / 0x002D | - |
| `voltage_limit1/2` | 0x0025 / 0x002E | V |
| `voltage_alarm_delay1/2` | 0x0026 / 0x002F | s |
| `current_limit1/2` | 0x0027 / 0x0030 | A |
| `current_alarm_delay1/2` | 0x0028 / 0x0031 | s |
| `temperature_limit1/2` | 0x0029 / 0x0032 | °C |
| `temperature_alarm_delay1/2` | 0x002A / 0x0033 | s |
| `noise_current` | 0x0021 | A |
| `modbus_address` | 0x0004 (high byte) | - |

### Selects

| Key | Register | Options |
|---|---|---|
| `baud_rate` | 0x0004 (bits 3-0) | 4800, 9600, 19200, 38400 |
| `data_format` | 0x0004 (bits 7-6) | 8N1, 8E1, 8O1, 8N2 |

### Switches

| Key | Register | Notes |
|---|---|---|
| `relay1/2` | write 0x002B / 0x0034, state 0x004B / 0x0057 | forces the output on (0xFF00) / off (0xF000) |
| `trip_on_voltage_alarm1/2` | 0x002B / 0x0034, bit 0 | alarm protection |
| `trip_on_current_alarm1/2` | 0x002B / 0x0034, bit 1 | alarm protection |
| `trip_on_temperature_alarm1/2` | 0x002B / 0x0034, bit 2 | alarm protection |
| `buzzer` | 0x0022 |  |

### Buttons

| Key | Register | Action |
|---|---|---|
| `reset_energy1/2` | 0x0045-46 / 0x0051-52 | writes 0 |
| `refresh` | - | polls both controllers now |

## Notes

* The meter only documents functions 0x03 and 0x10: single registers are also written with 0x10.
* Current and power are bidirectional: both are decoded as signed 32-bit values (two's complement), although the
  manual says unsigned. The positive direction depends on the orientation of the current transformer.
* **Relay polarity is to be checked on the device.** The manual says 0xFF00 "opens" the relay and status 0x0001 is
  "opening". The component reports this as *on*. If it is the other way round, add `inverted: true` to the relay switch.
* Forcing a relay on / off bypasses the alarm protection. Toggling a `trip_on_*` switch writes the alarm mask again,
  which restores the automatic mode. The mask cannot be read while the relay is forced: after an ESP reboot in that
  state, set the three `trip_on_*` switches again.
* `modbus_address`, `baud_rate` and `data_format` change how the meter communicates: update `uart` and the `address`
  of both `modbus_controller`s afterwards.
* The limits of the numbers are not given by the manual; they are set from the meter specifications.

## License

MIT License

Copyright (c) 2026 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR PERFORMANCE OF THE SOFTWARE.
