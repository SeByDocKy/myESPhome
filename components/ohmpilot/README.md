# ohmpilot - ESPHome component for the Fronius Ohmpilot

Drives a Fronius Ohmpilot (solar heating-rod controller) over Modbus without a Fronius inverter: the ESP32 writes
the power set point, sends the time and reads the measurements back.

> **Experimental.** The register map was reverse engineered from GEN24 <-> Ohmpilot captures
> ([roelof4/Ohmpilot](https://github.com/roelof4/Ohmpilot)) and cross-checked with
> [mstroh76/cohmpilot](https://github.com/mstroh76/cohmpilot) and the
> [Photovoltaikforum register map thread](https://www.photovoltaikforum.com/thread/228127-ohmpilot-modbus-tcp-register-map/).
> It has not been tested on hardware yet.

## Wiring

- **Modbus RTU**: RS485 transceiver to the Ohmpilot D+/D-/GND, default address 40 (DIP switches 1-3),
  termination with DIP 5. The captures are from the GEN24 Modbus bus (9600 baud assumed).
- **Modbus TCP**: Ohmpilot on the LAN, port 502. Requires `tcp_uart` + `modbus_tcp_uart`
  (ESPHome PRs #20061 / #20198). Forum users report that any unit id is accepted over TCP.
- Only one master. An Ohmpilot already paired with an inverter / Datamanager keeps taking its set points:
  unplugging the RS485 cable is not enough (it falls back to Modbus TCP), and the pairing reportedly cannot be
  removed. Block its access to TCP port 502 of the Ohmpilot (firewall). Pairing is not required to drive it.

## Configuration

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [ohmpilot]

modbus_controller:
  - id: ohmpilot_controller
    modbus_id: modbus_0
    address: 40
    update_interval: 2s

ohmpilot:
  id: ohmpilot_1
  modbus_controller_id: ohmpilot_controller
  time_id: my_time
  max_power: 3000
```

Ready to use examples, at the root of the component:

| File | Transport | Content |
|---|---|---|
| `example_ohmpilot_rtu.yaml` | Modbus RTU | Minimal set of entities for a first try |
| `example_ohmpilot_tcp.yaml` | Modbus TCP | Same, through `device_modbus_tcp.yaml` of pvbrain2 |
| `test_ohmpilot_rtu.yaml` | Modbus RTU | Every entity |
| `test_ohmpilot_tcp.yaml` | Modbus TCP | Every entity |

| Option | Default | Description |
|---|---|---|
| `modbus_controller_id` | required | Controller polling the Ohmpilot |
| `info_modbus_controller_id` | main controller | Slower controller for the identification block |
| `time_id` | none | Time source; without it the Ohmpilot reports error 925 |
| `max_power` | required | Rated power of the heating element(s), 100..9000 W |
| `setpoint_interval` | `2s` | Set point write period (1..20 s) |
| `time_sync_interval` | `1h` | Time write period |
| `command_timeout` | `0s` (off) | Send 0 W if no new set point arrives within this delay |
| `temperature_hysteresis` | `2.0` | Hysteresis of `max_temperature`, in K |

## Entities

### Sensors
| Key | Unit | Description |
|---|---|---|
| `power` | W | Measured heating power |
| `current` | A | Current (meaning inferred from the captures) |
| `energy` | kWh | Total energy |
| `temperature` | °C | Ohmpilot temperature probe |
| `status_code` | - | Raw status register |
| `applied_setpoint` | W | Value actually written |
| `device_max_power` | W | Maximum power of the device (meaning uncertain) |
| `heater_max_power` | W | Maximum power of heater 1 |
| `min_temperature_1` | °C | Minimum temperature, first time slot |
| `max_temperature_setting` | °C | Maximum temperature configured in the Ohmpilot |

### Text sensors
| Key | Description |
|---|---|
| `manufacturer` | Manufacturer |
| `model` | Device name |
| `serial_number` | Serial number |
| `firmware_version` | Firmware version |
| `status` | 0/1 Running, 2 Legionella protection, 3 Critical fault, 4 Fault, 5 Boost |
| `description` | Name given to the Ohmpilot |
| `connected_to` | Paired inverter (`FRO:...`) |
| `language` | Language of the web interface |
| `heater_mode` | Heater 1 mode: Manual / Auto |

### Binary sensors
| Key | Description |
|---|---|
| `connected` | The Ohmpilot answers |
| `temperature_limit` | Heating blocked by `max_temperature` |
| `command_timeout` | Heating blocked by `command_timeout` |
| `adapt_day_curve` | Day curve adaptation enabled |
| `max_temperature_enabled` | Maximum temperature limit of the Ohmpilot enabled |

The configuration entities are read only, polled only when declared, and come from the community register map
(never seen in the captures). Remove one if the Ohmpilot answers its read with a Modbus exception.

### Numbers
| Key | Description |
|---|---|
| `power_setpoint` | Requested power, 0..`max_power` (0 W after reboot) |
| `max_temperature` | Temperature limit, 0 = disabled, saved in flash |

### Switches
| Key | Description |
|---|---|
| `control` | ON: write the set point. OFF: send 0 W once, then stop writing |

### Output
Float output: 0..1 maps to 0..`max_power`, for a regulator such as a PID. Use either the output or the
`power_setpoint` number: the last command wins.

## Registers (wire addresses, FC03 / FC16, big endian)

| Address | Count | Content |
|---|---|---|
| 40004 | 39 | Manufacturer, model, serial number, version |
| 40399 | 5 | Time write: `0, 0, epoch_hi, epoch_lo, UTC offset in minutes` |
| 40404 | 1 | Language (2 characters) |
| 40405 | 2 | Device max power, u32, W |
| 40408 | 2 | Heater 1 max power, u32, W |
| 40419 | 1 | Adapt day curve (0/1) |
| 40420 | 1 | Minimum temperature 1 (0.1 °C) |
| 40434 | 10 | Description |
| 40444 | 3 | Heater 1 mode (0 manual, 1 auto), max temperature enabled, max temperature (0.1 °C) |
| 40451 | 16 | Paired inverter |
| 40599 | 2 | Power set point, int32, W |
| 40799 | 10 | status, power (u32, W), current (u32, mA), energy (u64, Wh), temperature (0.1 °C) |

## Heartbeat

No dedicated heartbeat register is known: the GEN24 captures only show writes to the set point (40599, about every
2 s) and to the time (40399, hourly), and the community register map lists none (many of its registers are still
unknown). The periodic write of the set point, even 0 W, is what keeps the link alive. The component rewrites it
every `setpoint_interval` (2 s by default), so no automation is needed. With `control` OFF, or if the ESP32 stops,
the writes stop; a forum user reports that the heater is then switched off after 50 s (error 926).

## Safety

`max_temperature` and `command_timeout` are software conveniences, not safety devices. Keep the mechanical safety
thermostat of the heating element. A forum user reports that the Ohmpilot switches the heater off after 50 s without
a set point (error 926, "no connection to the inverter"); not verified here.

## Known behaviour (reported by users, not verified here)

- Real consumption about 90 W above the set point: a closed loop on the grid meter absorbs it.
- Error 925 if the time is not sent for 24 h.

## License

MIT License

Copyright (c) 2026 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS
OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
