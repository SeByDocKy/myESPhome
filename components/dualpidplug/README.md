# dualpidplug

Brand independent power regulator for **plug & play batteries** (zero injection / self-consumption),
as a native ESPHome external component. It is derived from `dualpidpcm`, with everything expressed in **watts**
and no assumption about the battery voltage or brand.

It reads the grid power from any sensor and drives the battery through two float outputs:

```
grid meter (W) ──> dualpidplug ──> charging_output    (0..1) ──> battery component
                                └─> discharging_output (0..1) ──>
```

> **Status:** tested on ESPHome `host` builds against a simulated battery. Not yet tested on a real battery.

## Compatible battery components

Any component exposing two power outputs works.

| Component | `charge_power` / `discharge_power` outputs |
|---|---|
| `samduo`, `zensdk`, `anker_solix`, `marstek`, `indevolt`, `indevolt_modbus`, `hibattery`, `ecoflow_stream` | yes |
| `bluetti` | no power setpoint available |
| `jackerysv3` | only `max_output_power`, no charge power |

**Marstek:** set `auto_rs485_control: true` in the `marstek:` hub (default `false`), otherwise the battery ignores
the commands of the regulator. Also give it back on release:

```yaml
marstek:
  # ...
  auto_rs485_control: true   # required

dualpidplug:
  # ...
  on_release:
    - switch.turn_off: rs485_control_mode
```

**Indevolt (Modbus):** set `auto_realtime_control: true` in the `indevolt_modbus:` hub (default `false`), give the
battery back with `select.set` (`system_mode` = `Self-consumption`) in `on_release`, and throttle the meter to 3 s.

## Sign conventions

- Grid power (`input_id`): **> 0 = import**, < 0 = export.
- Battery command (`target` sensor): **> 0 = charge**, < 0 = discharge.
- `error` = grid power − `setpoint`. A positive error asks for more discharge (or less charge).

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome@main
    components: [dualpidplug]
```

## Minimal configuration

```yaml
dualpidplug:
  id: regulator
  input_id: grid_power_meter
  charging_output_id: battery_charge_output
  discharging_output_id: battery_discharge_output
  max_charging_power: 800
  max_discharging_power: 800

switch:
  - platform: dualpidplug
    dualpidplug_id: regulator
    activation:
      name: ${name}_activation
```

Complete, standalone examples:

- [`test_dualpidplug_samduo.yaml`](test_dualpidplug_samduo.yaml)
- [`test_dualpidplug_zensdk.yaml`](test_dualpidplug_zensdk.yaml)
- [`test_dualpidplug_anker_solix.yaml`](test_dualpidplug_anker_solix.yaml)
- [`test_dualpidplug_marstek.yaml`](test_dualpidplug_marstek.yaml)
- [`test_dualpidplug_indevolt_modbus.yaml`](test_dualpidplug_indevolt_modbus.yaml)

## Hub options

| Option | Default | Description |
|---|---|---|
| `id` | generated | Hub id |
| `input_id` | required | Grid power sensor in W. One regulation step per published value |
| `charging_output_id` | required | Float output, 1.0 = `max_charging_power` |
| `discharging_output_id` | required | Float output, 1.0 = `max_discharging_power` |
| `battery_soc_id` | - | Battery SOC sensor (%), enables `min_soc` / `max_soc` |
| `max_charging_power` | required | W. **Must match the maximum of the battery component** |
| `max_discharging_power` | required | W. Same remark |
| `meter_timeout` | `30s` | Without a grid value for this long: stop and release the battery |
| `idle_confirm` | `3s` | How long the stop condition must hold before going idle |
| `derivative_filter` | `2s` | Time constant of the low pass filter of the derivative term |
| `on_engage` | - | Automation run before the first command sent to the battery |
| `on_release` | - | Automation run after the regulator stopped (switched off or meter lost) |

Several hubs can be declared (one per battery); add `dualpidplug_id:` on every platform entry.

`on_engage` / `on_release` hold what is specific to a battery, for instance handing control back to the
vendor logic:

```yaml
dualpidplug:
  # ...
  on_release:
    - button.press: samduo_release_control
```

## How it works

### States

`idle` (both outputs at 0) → `charge` or `discharge`, with distinct start and stop thresholds:

| Direction | Starts when | Stops when |
|---|---|---|
| Discharge | `error > min_discharging_power + self_consumption + delta_idle_discharging` | `error < min_discharging_power + self_consumption` |
| Charge | `error < -(min_charging_power + delta_idle_charging)` | `error > -min_charging_power` |

- A direction stops only when its command is already at the minimum, and after `idle_confirm`.
- Charge ↔ discharge can switch directly, without going through idle.
- `self_consumption` (idle consumption of the battery) raises the discharge thresholds only: discharging to
  cover less than what the battery itself consumes is pointless. Default 0, measure yours.

With the defaults (`min` 20 W, `delta_idle` 30 W):

| `self_consumption` (W) | Discharge start / stop (W of import) | Charge start / stop (W of surplus) |
|---|---|---|
| 0 | 50 / 20 | 50 / 20 |
| 35 | 85 / 55 | 50 / 20 |

### PID modes

The `pid_mode` switch selects the law. Each mode keeps **its own `kp`, `ki`, `kd`** (stored in flash);
the three number entities show the values of the active mode.

| `pid_mode` | Law | Default `kp` / `ki` / `kd` |
|---|---|---|
| off: incremental | `command -= kp·error + ki·∫error + kd·Δ(d grid/dt)` | 0.10 / 0 / 0 |
| on: standard | `command = -(kp·error + ki·∫error + kd·d grid/dt)` | 0.20 / 0.10 / 0 |

The derivative is taken on the grid power (no kick on a setpoint change) and low pass filtered.
Anti-windup: the integral is frozen while the command is saturated.

**Tuning advice**

- In simulation the **standard** mode settles faster and overshoots less with a slow battery. Try it first.
- Incremental: `kp` is the share of the error corrected per meter sample, independent of the battery size.
  Lower it if the command oscillates, raise it if it is too slow. Leave `ki` at 0.
- Standard: `ki` is in 1/s and sets the speed; `kp` adds reactivity.
- `kd` brought little in simulation. Keep 0 unless you see overshoots you cannot remove otherwise.
- A slower battery or meter needs lower gains.

### SOC limits

With `battery_soc_id`: no discharge at or below `min_soc`, no charge at or above `max_soc`, with a 2 % hysteresis.
If the SOC is unknown, nothing is blocked (the battery protects itself).

### Safety

- Nothing is written to the battery before the `activation` switch is on and a threshold is crossed.
- Switching `activation` off writes 0 W, then runs `on_release`.
- If no grid value arrives for `meter_timeout`, same thing, and the mode shows `meter lost`.
  It resumes by itself when the meter comes back.
- A Home Assistant sensor only publishes **changes**: a perfectly stable meter would look silent. Use a meter
  that updates every second or so (real power readings are noisy enough), or raise `meter_timeout`.
- `manual_override` stops the regulator without touching the outputs, so that you can drive them yourself.
- Disable the vendor self-consumption logic of the battery: two regulators on the same meter fight each other.

## Entities

### Sensors

| Key | Unit | Description |
|---|---|---|
| `error` | W | Grid power − setpoint |
| `input` | W | Grid power as received |
| `target` | W | Command sent to the battery (> 0 charge, < 0 discharge) |
| `charging_power` | W | Charge command (0 when not charging) |
| `discharging_power` | W | Discharge command, positive (0 when not discharging) |

### Text sensors

| Key | Values |
|---|---|
| `mode` | `off`, `manual`, `idle`, `charge`, `discharge`, `meter lost` |

### Binary sensors

| Key | Description |
|---|---|
| `deadband` | Regulator active but idle (inside the thresholds) |
| `meter_lost` | No grid value for `meter_timeout` |

### Numbers

| Key | Unit | Range | Default | Description |
|---|---|---|---|---|
| `setpoint` | W | -1000..1000 | 10 | Grid power to hold (> 0 keeps a small import) |
| `kp` | - | 0..2 | see PID modes | Proportional gain |
| `ki` | 1/s | 0..2 | see PID modes | Integral gain |
| `kd` | s | 0..5 | 0 | Derivative gain |
| `min_charging_power` | W | 0..500 | 20 | Smallest charge command |
| `max_charging_power` | W | 0..hub limit | hub limit | Largest charge command |
| `min_discharging_power` | W | 0..500 | 20 | Smallest discharge command |
| `max_discharging_power` | W | 0..hub limit | hub limit | Largest discharge command |
| `self_consumption` | W | 0..200 | 0 | Idle consumption of the battery |
| `delta_idle_charging` | W | 0..500 | 30 | Restart hysteresis, charge |
| `delta_idle_discharging` | W | 0..500 | 30 | Restart hysteresis, discharge |
| `min_soc` | % | 0..100 | 10 | Stop discharging |
| `max_soc` | % | 0..100 | 100 | Stop charging |

All numbers are stored in flash.

### Switches

| Key | Default | Description |
|---|---|---|
| `activation` | off | Runs the regulator |
| `manual_override` | off | Regulator hands off, outputs untouched |
| `pid_mode` | off | off: incremental, on: standard |
| `allow_charging` | on | Charge allowed |
| `allow_discharging` | on | Discharge allowed |

The states are restored after a reboot (`restore_mode` can be changed on each switch).

## License

MIT License

Copyright (c) 2027 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and
to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of
the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
DEALINGS IN THE SOFTWARE.
