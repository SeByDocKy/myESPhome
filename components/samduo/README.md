# ESPHome `samduo` component

Local control of SAMDUO plug & play batteries (Nex E6000 / E6000H, ...) through the SAMDUO Open API V1.0,
over **Wi-Fi (TCP port 3335)** or **RS485**. This is not Modbus: requests and answers are JSON messages.

Behaviour of the firmware was taken from [StekkerDeal/samduo-local](https://github.com/StekkerDeal/samduo-local) (MIT).

> **Status:** tested on the ESPHome `host` platform against a simulated battery only. Not yet tested on ESP32 hardware
> or on a real battery. RS485 follows the specification, no implementation of it is known.

## Before you start

- In the SAMDUO app, turn **HEMS Managed off**. When it is on, setpoints are acknowledged but ignored.
- Over TCP the battery serves **one client only**: stop any other integration using port 3335.
- Give the battery a DHCP reservation, the IP address is fixed in the YAML.

## Wiring the bus

The hub only needs a `uart` bus and the `framing` matching what is on it.

| Link | Bus | `framing` |
|---|---|---|
| Wi-Fi | [`tcp_uart`](https://esphome.io/components/tcp_uart/), port 3335 | `json` |
| RS485 | hardware `uart`, 115200 baud, A / B / GND | `rs485` |
| RS485 through an Ethernet / Wi-Fi gateway | `tcp_uart` to the gateway | `rs485` |

## Configuration

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome@main
    components: [samduo]
    refresh: 10s

tcp_uart:
  id: samduo_uart
  host: 192.168.1.70
  port: 3335
  timeout: 60s

samduo:
  id: samduo_1
  uart_id: samduo_uart
  framing: json
```

Full standalone examples: `test_samduo_tcp.yaml`, `test_samduo_rs485.yaml`. Entity package: `code/device_samduo.yaml`.

| Option | Default | Description |
|---|---|---|
| `uart_id` | only bus | The `uart` or `tcp_uart` bus |
| `framing` | required | `json` or `rs485` |
| `poll_interval` | `5s` | Data polling |
| `max_charge_power` | `800` | W, up to 2600 |
| `max_discharge_power` | `800` | W, up to 2600 |
| `control_timeout` | `90s` | Watchdog of the battery, 10 s to 1 h |
| `keepalive_interval` | `30s` | Setpoint refresh, shorter than `control_timeout` |
| `sn` | learned | Serial number |
| `source_id` | `0x02` | Source byte of RS485 frames |

Check that the power limits are allowed where you live.

## Entities

**Power sign: positive = charging, negative = discharging** (the opposite of the SAMDUO specification).
Turn the `samduo_sign` switch on to get the SAMDUO convention (positive = discharging) instead. It applies to
`ac.grid_power`, `ac.offgrid_power` and `power_setpoint`, and is kept in flash across reboots. Toggling it does not
change what the battery is doing. The outputs, `battery_status` and the power limits are not affected.

### Sensors

| Key | Unit | Notes |
|---|---|---|
| `ac.grid_power` | W | signed |
| `ac.offgrid_power` | W | signed |
| `ac.grid_voltage`, `ac.offgrid_voltage` | V | |
| `ac.grid_frequency` | Hz | |
| `ac.energy_charged`, `ac.energy_discharged` | kWh | |
| `battery.soc`, `battery.soh` | % | |
| `battery.voltage` | V | scale to be checked on a real battery |
| `temperature_1`, `temperature_2` | °C | |
| `inverter_state`, `error_code` | | raw codes, 0 = normal |
| `control_time_left` | s | remaining time of the setpoint |

### Text sensors

| Key | Notes |
|---|---|
| `serial_number` | |
| `inverter_status` | `Normal` or `Unknown (n)` |
| `battery_status` | `Charging`, `Discharging`, `Idle` |
| `inverter_version`, `bms_version`, `ems_version` | |

### Binary sensors

| Key | Notes |
|---|---|
| `connected` | off after 3 unanswered requests or a lost link |
| `external_control_blocked` | setpoint not followed, check *HEMS Managed* |

### Numbers

| Key | Notes |
|---|---|
| `power_setpoint` | W, takes control of the battery; range is ± the larger limit, then clamped per direction |

### Switches

| Key | Notes |
|---|---|
| `backup` | off-grid backup output |
| `samduo_sign` | off by default; on: SAMDUO power sign (positive = discharging) |

### Buttons

| Key | Notes |
|---|---|
| `release_control` | 0 W for 5 s, then the battery is on its own again |

### Outputs

| Key | Notes |
|---|---|
| `charge_power` | 0..1 of `max_charge_power` |
| `discharge_power` | 0..1 of `max_discharge_power` |

The two outputs are combined into one signed setpoint. Any write, even 0, takes control of the battery.

## How control works

- Nothing is written to the battery until a number, output or switch is used.
- The setpoint is sent again every `keepalive_interval`, and when the battery comes back after a silence.
- Power writes are spaced by at least 1 s, the latest value wins.
- If the ESP32 stops, the setpoint expires after `control_timeout`.

## License

MIT License

Copyright (c) 2027 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
