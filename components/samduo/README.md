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

Full standalone examples: `test_samduo_tcp.yaml`, `test_samduo_rs485.yaml`, `test_samduo_zeroinjection.yaml`. Entity package: `code/device_samduo.yaml`.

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

Every entity is optional: declare only what you need. With several batteries, add `samduo_id:` to each platform block.

**Power sign: positive = charging, negative = discharging** (the opposite of the SAMDUO specification).
Turn the `samduo_sign` switch on to get the SAMDUO convention (positive = discharging) instead. It applies to
`ac.grid_power`, `ac.offgrid_power` and `power_setpoint`, and is kept in flash across reboots. Toggling it does not
change what the battery is doing. The outputs, `battery_status` and the power limits are not affected.

The examples below assume `substitutions: { name: samduo }`.

### Sensors

Refreshed every `poll_interval`. All are set to *unknown* when the battery stops answering.

| Key | Unit | Battery field | Description |
|---|---|---|---|
| `ac.grid_power` | W | `inv_gridp` | Power exchanged on the AC plug, signed |
| `ac.offgrid_power` | W | `inv_offgridp` | Power of the backup (off-grid) output, signed |
| `ac.grid_voltage` | V | `inv_gridv` | Grid voltage |
| `ac.offgrid_voltage` | V | `inv_offgridv` | Backup output voltage |
| `ac.grid_frequency` | Hz | `inv_gridf` | Grid frequency |
| `ac.energy_charged` | kWh | `inv_gridAcwh` | Total energy taken from the grid |
| `ac.energy_discharged` | kWh | `inv_gridAdwh` | Total energy returned to the grid |
| `battery.soc` | % | `bms_soc` | State of charge |
| `battery.soh` | % | `bms_soh` | State of health |
| `battery.voltage` | V | `bms_vol` | Battery voltage, scale to be checked on a real battery |
| `temperature_1`, `temperature_2` | °C | `inv_temp1`, `inv_temp2` | Inverter temperatures |
| `inverter_state` | | `inv_state` | Raw code, 0 = normal |
| `error_code` | | `inv_err1` | Raw code, 0 = no error |
| `control_time_left` | s | `timeLeft` | Time before the current setpoint expires, read while in control |

```yaml
sensor:
  - platform: samduo
    ac:
      grid_power:
        name: ${name}_grid_power
      energy_charged:
        name: ${name}_energy_charged
      energy_discharged:
        name: ${name}_energy_discharged
    battery:
      soc:
        name: ${name}_soc
        id: battery_soc
    temperature_1:
      name: ${name}_temperature_1
    control_time_left:
      name: ${name}_control_time_left
```

`energy_charged` and `energy_discharged` can be used directly in the Home Assistant energy dashboard.

### Text sensors

| Key | Values |
|---|---|
| `serial_number` | Learned from the first answer |
| `inverter_status` | `Normal`, or `Unknown (n)` |
| `battery_status` | `Charging`, `Discharging`, `Idle` (within ±10 W) |
| `inverter_version`, `bms_version`, `ems_version` | Firmware versions |

```yaml
text_sensor:
  - platform: samduo
    battery_status:
      name: ${name}_battery_status
    serial_number:
      name: ${name}_serial_number
```

### Binary sensors

| Key | On when |
|---|---|
| `connected` | The battery answers (off after 3 unanswered requests or a lost link) |
| `external_control_blocked` | The measured power does not follow the setpoint: check *HEMS Managed* in the app |

```yaml
binary_sensor:
  - platform: samduo
    connected:
      name: ${name}_connected
    external_control_blocked:
      name: ${name}_external_control_blocked
      on_press:
        - logger.log:
            level: WARN
            format: "Setpoint ignored: turn HEMS Managed off in the SAMDUO app"
```

### Numbers

| Key | Unit | Description |
|---|---|---|
| `power_setpoint` | W | Takes control of the battery. The range is ± the larger limit, the value is then clamped per direction |

Writing `0` keeps control and holds the battery at rest. Use `release_control` to give it back.

```yaml
number:
  - platform: samduo
    power_setpoint:
      name: ${name}_power_setpoint
      id: setpoint
```

### Switches

| Key | Default | Description |
|---|---|---|
| `backup` | read from the battery | Backup (off-grid) output |
| `samduo_sign` | off, kept in flash | On: SAMDUO power sign (positive = discharging) |

```yaml
switch:
  - platform: samduo
    backup:
      name: ${name}_backup
    samduo_sign:
      name: ${name}_samduo_sign
```

### Buttons

| Key | Action |
|---|---|
| `release_control` | Sends 0 W for 5 s, then stops driving the battery |

```yaml
button:
  - platform: samduo
    release_control:
      name: ${name}_release_control
      id: release
```

After a release, turn *HEMS Managed* back on in the app if you want the battery's own self-consumption.

### Outputs

Float outputs for regulation components. Both are combined into one signed setpoint: `charge - discharge`.

| Key | Level 0..1 maps to |
|---|---|
| `charge_power` | 0 .. `max_charge_power` |
| `discharge_power` | 0 .. `max_discharge_power` |

Any write, even 0, takes control of the battery.

```yaml
output:
  - platform: samduo
    charge_power:
      id: samduo_charge_output
    discharge_power:
      id: samduo_discharge_output
```

## Examples

The examples use the ids `setpoint`, `release` and `battery_soc` declared above, and the default sign
(`samduo_sign` off). They have not been tried on a real battery.

### Charge at night, discharge in the evening

```yaml
time:
  - platform: sntp
    on_time:
      - seconds: 0
        minutes: 0
        hours: 2
        then:
          - number.set:
              id: setpoint
              value: 600      # charge
      - seconds: 0
        minutes: 0
        hours: 6
        then:
          - button.press: release
      - seconds: 0
        minutes: 0
        hours: 19
        then:
          - if:
              condition:
                sensor.in_range:
                  id: battery_soc
                  above: 20
              then:
                - number.set:
                    id: setpoint
                    value: -400   # discharge
      - seconds: 0
        minutes: 0
        hours: 23
        then:
          - button.press: release
```

### Zero injection from a grid meter

For a complete regulator (PID, deadband, SOC limits, meter watchdog) use the
[`dualpidplug`](../dualpidplug/README.md) component: see `test_samduo_zeroinjection.yaml`.

A lighter version, without an extra component, is shown below. The meter here comes from Home Assistant, positive when importing. The script releases the battery if the meter
stops reporting: without it, the last setpoint would be refreshed for ever.

```yaml
sensor:
  - platform: homeassistant
    entity_id: sensor.grid_power        # your meter
    id: house_grid_power
    filters:
      - throttle: 3s                    # give the battery time to react
    on_value:
      then:
        - if:
            condition:
              lambda: return !std::isnan(x);
            then:
              - script.execute: meter_watchdog
              - number.set:
                  id: setpoint
                  value: !lambda |-
                    const float target = 20.0f;   // keep a small import
                    const float gain = 0.5f;      // lower it if the power oscillates
                    const float current = std::isnan(id(setpoint).state) ? 0.0f : id(setpoint).state;
                    return clamp(current - gain * (x - target), -800.0f, 800.0f);

script:
  - id: meter_watchdog
    mode: restart
    then:
      - delay: 30s
      - button.press: release
```

### Manual test of the outputs

```yaml
number:
  - platform: template
    name: ${name}_charge_level
    min_value: 0
    max_value: 100
    step: 5
    unit_of_measurement: "%"
    optimistic: true
    on_value:
      then:
        - output.set_level:
            id: samduo_charge_output
            level: !lambda return x / 100.0f;
```

### From Home Assistant

The number can be driven by any automation. Adapt the entity id to yours.

```yaml
automation:
  - alias: Samduo solar charge
    trigger:
      - platform: time
        at: "12:00:00"
    action:
      - service: number.set_value
        target:
          entity_id: number.samduo_power_setpoint
        data:
          value: 500
```

### Two batteries

One bus and one hub per battery. Every platform block then needs its `samduo_id`.

```yaml
tcp_uart:
  - id: uart_a
    host: 192.168.1.70
    port: 3335
  - id: uart_b
    host: 192.168.1.71
    port: 3335

samduo:
  - id: battery_a
    uart_id: uart_a
    framing: json
  - id: battery_b
    uart_id: uart_b
    framing: json

sensor:
  - platform: samduo
    samduo_id: battery_a
    battery:
      soc:
        name: ${name}_a_soc
  - platform: samduo
    samduo_id: battery_b
    battery:
      soc:
        name: ${name}_b_soc
```

## Troubleshooting

| Symptom | Check |
|---|---|
| `connected` stays off | IP address; no other client on port 3335 (Home Assistant integration, second ESP32) |
| Setpoint accepted but nothing happens | *HEMS Managed* off in the app; battery not full or empty |
| Power lower than requested | Limits set in the app and `max_charge_power` / `max_discharge_power` |
| RS485 silent | A / B swapped; DE/RE (`flow_control_pin`); 115200 baud; RS485 exists on E6000 / E6000H only |

`logger: level: VERBOSE` shows every JSON message sent and received.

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
