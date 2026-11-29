# `hibattery` — Hoymiles HiBattery 4020 X over local MQTT

Native ESPHome component for the Hoymiles HiBattery. The battery is an MQTT **client**: it connects to the
[`mqtt_broker`](../mqtt_broker/README.md) component running on the same ESP32, and Home Assistant sees plain
ESPHome entities. No Mosquitto, no MQTT integration.

```
 HiBattery  <--MQTT-->  mqtt_broker + hibattery (ESP32)  <--native API-->  Home Assistant
```

> **Status: not yet tested on a real battery.** Written from the Hoymiles MQTT protocol guide and from public
> third party integrations; checked against a simulated battery only.

## Battery setup

In the S-Miles Home app: device settings → **MQTT Service** → enable, server = IP address of the ESP32, port =
`mqtt_broker` port. The broker has no TLS. If you set a user name / password on the broker, enter the same in the
app.

Give the ESP32 a fixed IP address. The `device_id` is the `MSA-...` identifier of the topics: with
`log_traffic: true` on the broker it is visible in the log.

## Configuration

```yaml
external_components:
  - source: "github://SeByDocKy/myESPhome@main"
    components: [hibattery, mqtt_broker]

mqtt_broker:
  id: broker
  port: 1883

hibattery:
  id: hib
  mqtt_broker_id: broker
  device_id: "MSA-280000000000"
```

| Option | Default | Description |
|---|---|---|
| `device_id` | required | identifier used in the MQTT topics |
| `topic_prefix` | `homeassistant` | first topic level |
| `setpoint_refresh` | `10s` | period at which the power setpoint is repeated (1..50 s) |
| `offline_timeout` | `30s` | offline after this long without data |
| `max_power` | `2500` | bound of the power settings, in W |
| `tou_plans` | none | day plans offered by the `tou_plan` select |

A complete example with every entity is in [`test_hibattery.yaml`](test_hibattery.yaml). Use one `hibattery:`
block per battery. System values and commands belong to the master (or standalone) unit.

## Sign convention

**Battery power and power setpoint: positive = charging, negative = discharging.** This is the opposite of the
Hoymiles protocol; the component converts `bat_p`, `sys_bat_p` and `power_ctrl`. `battery.current` is already
negative while discharging on the wire.

Other powers are passed through unchanged. As observed on the wire: `system.grid_power` is positive while
importing, `grid.power` is positive when the unit feeds the house, `eps.power` is negative when power enters the
off-grid port.

## Entities and refresh rates

| Source | Period | Entities |
|---|---|---|
| `quick/state` | 1 s | SOC, battery / PV / grid / EPS power, `system.*` powers, status, heating |
| `system/state` | 5 min | daily energies, EMS mode |
| `device/state` | 5 min | voltages, currents, temperature, counters, per PV input, per pack |

* `battery.power` is the Hoymiles `bat_p`. In the one capture available it equals the inverter port power;
  `battery.dc_power` (`bat_v × bat_i`, 5 min) is the power at the cells.
* PV inputs `pv0`..`pv3` and packs `pack0`..`pack3` are numbered from 0 (from 1 on the wire).

## Power control

Writing `number.power_setpoint` switches the battery to `mqtt_ctrl`, sends the value and repeats it every
`setpoint_refresh`. The number is empty while the component does not drive the battery.

The repetition stops when: `release_control` is pressed (back to `general`), another EMS mode is selected, a TOU
plan is sent, the battery goes offline, the battery reports another mode, a command cannot be delivered, or the
ESP32 reboots (nothing is restored). Without repetition the battery falls back to its own control after about a
minute.

> **Charging through `mqtt_ctrl` may not work on your firmware.** A user of a 4020 X reports that firmware 1.2.4
> ignores negative wire values (= charge requests). Check with a small positive setpoint; if nothing happens, use
> a TOU `forced_charge` slot.

An EMS mode changed from the app is only seen with the next `system/state` (up to 5 min).

## Float outputs

For regulation loops (PID, zero injection). All take 0..1.

```yaml
output:
  - platform: hibattery
    hibattery_id: hib
    discharge_power:
      id: hib_discharge
    charge_power:
      id: hib_charge
    max_output_power:
      id: hib_max_output
```

| Output | 1.0 means |
|---|---|
| `discharge_power` | largest discharge setpoint (`max_power`, or less if the battery announces less) |
| `charge_power` | largest charge setpoint (same rule) |
| `max_output_power` | output ceiling = `max_power` |

* `discharge_power` and `charge_power` drive the same setpoint, which is their difference
  (charge - discharge). Write 0 to the direction you do not use.
* A non zero value takes the control (`mqtt_ctrl`). A zero never takes it: it holds the battery at 0 W only once
  it is already driven.
* The outputs are **locked** after `release_control`, after selecting `general` or `tou_plan`, after a TOU plan is
  sent, or when the battery reports it left `mqtt_ctrl`. A running regulation loop therefore cannot retake the
  control. Select `mqtt_ctrl` or write `power_setpoint` to unlock them.
* After an offline period or an ESP32 reboot they are not locked: the next non zero value resumes the control.
* Setpoints are sent at most every 500 ms.

## TOU plans

Selecting an option of `select.tou_plan` (or pressing `send_tou_plan`) switches to `tou_plan`, sends the plan as
day plan 1, assigns it to the seven days and checks both acknowledgements; the outcome is in
`text_sensor.tou_result`. `read_tou_plan` reads Monday's plan back.

At boot the select shows the first plan of the list: this does not mean the battery holds it. When an exchange
fails, the battery stays in `tou_plan` mode with whatever plan it had. Selecting an EMS mode or pressing
`release_control` aborts an exchange in progress.

| Slot key | Values |
|---|---|
| `start`, `end` | `"00:00"`..`"24:00"`, 15 minute steps, no overlap, at most 12 slots |
| `mode` | `forced_charge`, `pv_charge`, `self_consumption` |
| `soc` | 10..100 %: charge stop (`forced_charge`, `pv_charge`) or discharge stop (`self_consumption`) |
| `power` | W, at least 100: charge (`forced_charge`) or discharge (`self_consumption`) limit |

The accepted power range depends on the firmware: a refusal shows as `error 7` in `tou_result`.

For plans built at run time, use the actions `hibattery.send_tou_day_plan` (`day_index` 1..8, `payload` = JSON
array of slots with the wire fields `mode, ts, te, sh, sl, pc, pd`) and `hibattery.send_tou_week_plan`
(`payload` = `[{"week":["Mon",...],"day_idx":1}]`). Wait for `tou_result` to be `ok` between two calls.

## License

MIT License

Copyright (c) 2026 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and
to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of
the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
IN THE SOFTWARE.
