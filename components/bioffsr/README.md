# bioffsr

Native ESPHome component implementing a **two-channel battery-current regulator**: the two-output extension of
[`offsr`](../offsr). It reads the battery current (and voltage) from ESPHome sensors, runs a single runtime-tunable
PID and shares its demand between **two** `float` outputs (`0.0 - 1.0`) with a `weight` number.

The regulation target (a battery current, in amperes) depends on the battery voltage: a *charging*, an *absorbing* or
a *floating* setpoint is selected automatically. Every parameter can be exposed as a Home Assistant entity and is
**persisted in flash**.

```
 sensor (battery_current_id) ──┐
 sensor (battery_voltage_id) ──┼──► [ bioffsr ] ──► output (output1_id, float 0..1)  = min(1, 2(1-weight)) x demand
 sensor (power_id, optional) ──┘      ▲  │     └──► output (output2_id, float 0..1)  = min(1, 2 weight) x demand
        number / switch / select ─────┘  ├──► sensor (error, output, output1, output2, target)
                                         └──► binary_sensor (thermostat_cut)
```

## Weight

The PID computes one demand `u` in `[output_min, output_max]`. The `weight` number (`0.0 - 1.0`, default `0.5`) tilts
it between the two channels with a share per channel:

`share1 = min(1, 2 x (1 - weight))` and `share2 = min(1, 2 x weight)`

| `weight` | share1 | share2 | output1 | output2 |
|---|---|---|---|---|
| `0.0` | 1 | 0 | `u` | `0` |
| `0.25` | 1 | 0.5 | `u` | `0.5 x u` (at least `output_min`) |
| `0.5` | 1 | 1 | `u` | `u` |
| `0.75` | 0.5 | 1 | `0.5 x u` (at least `output_min`) | `u` |
| `1.0` | 0 | 1 | `0` | `u` |

A channel that takes part (share > 0) is always kept in `[output_min, output_max]`; a channel excluded by the weight
(share 0) stays at `0`. So the weight reduces one channel only once it moves away from `0.5`, and the total capacity is
never lower than that of one channel.

## Control loop

The loop runs every time the **battery current** sensor publishes (no `update_interval`), in four steps:

1. **Target**: the battery voltage selects the setpoint (`< discharged_battery_voltage`: charging,
   `< charged_battery_voltage`: absorbing, otherwise floating).
2. **PID**: `error = current - target` (sign inverted by `reverse`). With `pid_mode` off the demand is incremental
   (previous demand + P + I + D terms, `Kp` acting as an integral gain); with `pid_mode` on it is the positional
   PID. The gains are scaled by `coeff_multiplier`. The result is clamped to `[output_min, output_max]`.
3. **Thermostat restart**: with a `power_id` sensor, when the load draws less than 2 W while the previous demand was at
   least `output_restart`, the demand is held at `output_restart` and `thermostat_cut` is raised.
4. **Cuts and split**: with `activation` off, or a battery voltage below `starting_battery_voltage`, the regulator is
   idle (outputs at `0`, or at `output_min` with `output_never_zero`). Otherwise the demand is tilted between the channels by `weight`.
   A disabled channel (`output1_enable` / `output2_enable` off) is driven to `0`.

`manual_override` freezes the regulator (outputs are left to something else).

## Directory layout

```
components/bioffsr/
├── __init__.py                    # hub: battery_current_id / battery_voltage_id / output1_id / output2_id / power_id
├── bioffsr.h / .cpp               # regulation loop
├── sensor/                        # error, output, output1, output2, target
├── binary_sensor/                 # thermostat_cut
├── switch/    bioffsr_switch.*    # one class for all the switches
├── number/    bioffsr_number.*    # one class for all the numbers
├── select/    bioffsr_select.*    # one class for the selects
├── test_bioffsr_default.yaml      # self-contained test configuration
└── README.md
```

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [bioffsr]
    refresh: 0s
```

## Configuration

```yaml
bioffsr:
  id: my_bioffsr
  battery_current_id: battery_current
  battery_voltage_id: battery_voltage
  output1_id: dimmer1
  output2_id: dimmer2
  power_id: load_power            # optional
```

### Hub

| Option | Required | Description |
|---|---|---|
| `battery_current_id` | yes | Battery current `sensor` (A, positive when charging). The loop runs on each new value |
| `battery_voltage_id` | yes | Battery voltage `sensor` (V), selects the charge stage |
| `output1_id` | yes | First `float` output |
| `output2_id` | yes | Second `float` output |
| `power_id` | no | Power `sensor` of the load (W), enables the thermostat restart |

### `sensor:` platform

| Key | Unit | Description |
|---|---|---|
| `error` | A | Regulation error `battery_current - target` (sign inverted by `reverse`) |
| `output` | | Final demand `u` after the thermostat restart and the cuts, before the split between the channels (idle level when cut) |
| `output1` | | Level actually written to the first output (`0` when disabled or excluded by `weight`) |
| `output2` | | Level actually written to the second output (`0` when disabled or excluded by `weight`) |
| `target` | A | Target battery current of the current stage (charging, absorbing or floating setpoint) |

### `binary_sensor:` platform

| Key | Description |
|---|---|
| `thermostat_cut` | On while the thermostat restart is active: the load draws less than 2 W although the previous demand was at least `output_restart`. Needs `power_id` |

### `switch:` platform

| Key | Default | Description |
|---|---|---|
| `activation` | off | Enables the regulator. Off: the outputs are idle (`0`, or `output_min` with `output_never_zero`) |
| `manual_override` | off | Freezes the regulator: the loop does nothing and the outputs keep their last level, so something else can drive them |
| `pid_mode` | off | On: positional PID (demand = P + I + D). Off: incremental form (previous demand + P + I + D), where `kp` acts as an integral gain |
| `reverse` | off | Inverts the sign of the error (load that must increase when the current drops) |
| `output_never_zero` | off | When idle, the channels that take part (`weight`) stay at `output_min` instead of `0` |
| `output1_enable` | on | Off: output1 is driven to `0` whatever the demand |
| `output2_enable` | on | Off: output2 is driven to `0` whatever the demand |

### `number:` platform

| Key | Default | Range (step) | Description |
|---|---|---|---|
| `charging_setpoint` | 20 A | 0 - 50 (0.2) | Target current below `discharged_battery_voltage` |
| `absorbing_setpoint` | 5 A | 0 - 20 (0.2) | Target current between the two voltage thresholds |
| `floating_setpoint` | 0 A | -2 - 2 (0.2) | Target current above `charged_battery_voltage` |
| `starting_battery_voltage` | 53 V | 50 - 60 (0.1) | Under-voltage protection: below it the regulator is idle |
| `charged_battery_voltage` | 55.8 V | 50 - 60 (0.1) | From this voltage the floating setpoint applies |
| `discharged_battery_voltage` | 55.6 V | 50 - 60 (0.1) | Below this voltage the charging setpoint applies |
| `kp` / `ki` / `kd` | 4 / 0 / 0 | 0 - 10 (0.1) | Proportional, integral and derivative gains (internally scaled by 0.001, 0.0001, 0.001 and by `coeff_multiplier`) |
| `output_min` | 0.18 | 0 - 1 (0.01) | Lower limit of the demand and of each channel that takes part |
| `output_max` | 0.85 | 0 - 1 (0.01) | Upper limit of the demand and of each channel |
| `output_restart` | 0.4 | 0 - 1 (0.01) | Level the demand is held at while the thermostat restart is active |
| `weight` | 0.5 | 0 - 1 (0.01) | Tilt between the channels: `0` output1 only, `0.5` both at `u`, `1` output2 only |

### `select:` platform

| Key | Options | Description |
|---|---|---|
| `coeff_multiplier` | `10`, `1` (default), `0.1`, `0.01` | Coarse range selector: multiplier applied to the P, I and D gains, to tune with a finer or coarser resolution than the `kp` / `ki` / `kd` step |

## Tuning hints

- Start with `pid_mode` off, `kp` small, `ki` and `kd` at `0`, and watch `error` and `output`.
- Use `coeff_multiplier` to change the range of all the gains at once.
- Check each channel alone first (`weight` `0` then `1`), then use `weight` `0.5` for both.

## Notes

- All the entities are optional; only declare the ones you need. Without the `activation` switch the regulator stays idle.
- The `time` component is required.
- `MULTI_CONF`: several regulators can coexist in the same node.

## Example

A complete configuration with every entity is in [`test_bioffsr_default.yaml`](test_bioffsr_default.yaml).

```yaml
number:
  - platform: bioffsr
    bioffsr_id: my_bioffsr
    kp:
      name: ${name}_kp
    weight:
      name: ${name}_weight
```

## Migration from the previous version

- The configuration keys are unchanged; `weight`, `output_never_zero`, the `coeff_multiplier` select and the
  `output1` / `output2` sensors are new.
- Saved values are kept (the preference keys did not change).
- `output1_enable` / `output2_enable` now both default to **on**, and a disabled output is driven to `0` instead of
  being left at its last value.

## License


This component is released under the MIT License.

```
MIT License

Copyright (c) 2026 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
