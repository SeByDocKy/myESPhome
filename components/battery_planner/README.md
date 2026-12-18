# battery_planner

Brand-independent battery planner for ESPHome. Every step (15 min) it solves a dynamic-programming problem over
the next 24 h (price, household load, PV forecast, battery losses, wear, value of the energy left at the end) and
drives **two float outputs**: one for charging and one for discharging, each expressed as a fraction of the
battery's maximum power. It runs on an ESP32 (ESP-IDF); the maths is the C++ kernel of the Python simulator in
single precision.

## Status

* `esphome config` and a host syntax check pass; the planner core is unit-tested on a PC (`test_planner_core.cpp`)
  and compared with the simulator's double-precision kernel: **identical first action on 300/300 scenarios** when
  the core is compiled in double precision. In single precision, 296 to 299 of 300 first actions are identical;
  the remaining ones are near-ties (cost differences were not quantified in EUR).
* **Not yet run on hardware.** Check the `compute_time` sensor first (the planner runs in its own FreeRTOS task,
  so the main loop is not blocked), then watch `planned_power`, `status` and the outputs with a battery
  disconnected or with log-only template outputs (see `test_battery_planner_default.yaml`).
* Not included yet: battery-specific efficiency curves in YAML (defaults of the simulator are used), state-of-health
  tracking, persistence of the learned load profile across reboots, `max_injection_power`.

## Requirements

* ESP32-S3 (any ESP32 with ESP-IDF works; the plan needs well under 100 kB of RAM, PSRAM is not required).
* `time:` (sntp or homeassistant), a **`solar_forecast` hub** declared in the config (PV forecast), two
  `output` of type float, four power sensors.
* Prices (and optionally the load forecast) pushed from Home Assistant with the two `api` actions below.

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [battery_planner, solar_forecast, open_meteo]
```

## Conventions

* Battery power: **> 0 = charge, < 0 = discharge**. Grid power: **> 0 = import**. PV power: >= 0.
* Household load = grid + PV - battery power (W). It is computed from the measurements.
* Output levels: `charge_output` and `discharge_output` are in 0..1 = power / `max_*_power`.
* Prices are in EUR/kWh, forecasts one value per `step`.

## Configuration

```yaml
api:
  actions:
    - action: set_prices            # EUR/kWh, first value = step containing start_epoch
      variables: {prices: float[], start_epoch: int}
      then:
        - lambda: id(planner)->set_prices(prices, start_epoch);
    - action: set_load_forecast     # optional, W; otherwise a daily profile is learned
      variables: {load_w: float[], start_epoch: int}
      then:
        - lambda: id(planner)->set_load_forecast(load_w, start_epoch);

battery_planner:
  id: planner
  charge_output: charge_out
  discharge_output: discharge_out
  soc_sensor: batt_soc              # %
  battery_power_sensor: batt_power  # W, > 0 = charge
  pv_power_sensor: pv_power         # W
  grid_power_sensor: grid_power     # W, > 0 = import
  pv_forecast: pv_forecast          # solar_forecast hub
  capacity: 5.0                     # kWh
  max_charge_power: 2400            # W
  max_discharge_power: 2400         # W
```

### Options

| Option | Default | Description |
|---|---|---|
| `charge_output`, `discharge_output` | required | Float outputs, 0..1 = fraction of the maximum power. |
| `soc_sensor` | required | State of charge (%). |
| `battery_power_sensor` | required | Battery power (W), > 0 = charge. |
| `pv_power_sensor` | required | PV production (W). |
| `grid_power_sensor` | required | Grid power (W), > 0 = import. |
| `pv_forecast` | none | Id of a `solar_forecast` hub. Without a valid forecast the planner assumes no PV (conservative). |
| `capacity` | required | Usable capacity (kWh). |
| `max_charge_power`, `max_discharge_power` | required | AC power limits (W). |
| `soc_min`, `soc_max` | `10`, `100` | SoC window (%); adjustable at runtime with the numbers. |
| `terminal_value` | `0.10` | Value (EUR/kWh) of the energy above `soc_min` at the end of the horizon. |
| `wear_cost` | `0.02` | Cost (EUR/kWh) of energy through the battery (charge + discharge). |
| `standby_power` | `25` | Battery own consumption (W). |
| `export_price_ratio` | `0` | Value of an exported kWh as a fraction of the price (0 = exports are worth nothing). |
| `step` | `15min` | Planning step; at least 1 min and a divisor of 24 h. |
| `horizon_steps` | `96` | Planning horizon in steps (96 x 15 min = 24 h). |
| `soc_levels` | `61` | SoC grid points of the DP. |
| `power_levels` | `9` | Power levels per direction (actions = 2 x levels - 1). |
| `default_price` | `0.2001` | Price (EUR/kWh) used until `set_prices` is called, and beyond the end of the price vector. |
| `grid_charge_margin` | `100` | Power (W) above the forecast PV surplus from which a charge counts as grid charging. |
| `update_interval` | `10s` | Control tick: reads the sensors and updates the outputs. The plan itself is recomputed each step, or when prices, forecasts or parameters change. |

## Control modes

* **`follow_load`** (default, the logic validated in the simulator): the plan chooses charge / idle / discharge for
  the current step; the power is then set from the *measured* load and PV: surplus charges the battery, a deficit
  is covered by discharging if the plan discharges. Grid charging happens at the planned power, only when
  `allow_grid_charge` is on.
* **`plan`**: outputs follow the planned power directly (open loop); without `allow_grid_charge` the charge is
  limited to the PV surplus.

Outputs are forced to 0 when the planner is disabled, the time or a sensor is missing, no plan has been computed
yet, or the last plan is older than two steps.

## Actions (Home Assistant)

| Action | Variables | Description |
|---|---|---|
| `set_prices` | `prices: float[]` (EUR/kWh), `start_epoch: int` | One price per step; the first belongs to the step containing `start_epoch`. Missing values repeat the last one. |
| `set_load_forecast` | `load_w: float[]` (W), `start_epoch: int` | Optional household load forecast, same convention. Without it a per-step daily profile is learned from the measured load (mean per step, blended over days, kept in RAM). |

## Entities

### Sensors

| Key | Unit | Description |
|---|---|---|
| `planned_power` | W | Planned battery power of the current step (> 0 = charge, < 0 = discharge). |
| `expected_cost` | EUR | Expected cost over the horizon, value of the stored energy included. |
| `load_power` | W | Estimated household load. |
| `charge_setpoint` | W | Charge power sent to `charge_output`. |
| `discharge_setpoint` | W | Discharge power sent to `discharge_output`. |
| `compute_time` | ms | Duration of the last plan (diagnostic). |

### Text sensors

| Key | Description |
|---|---|
| `status` | `charging`, `discharging`, `idle`, `disabled`, `waiting for time`, `waiting for sensors`, `waiting for first plan`, `stale plan`. |

### Binary sensors

| Key | Description |
|---|---|
| `plan_valid` | On while a fresh plan is applied. |

### Numbers

| Key | Range / step | Unit | Description |
|---|---|---|---|
| `terminal_value` | 0 to 0.5 / 0.005 | EUR/kWh | Runtime value of the stored energy at the end of the horizon. |
| `wear_cost` | 0 to 0.2 / 0.005 | EUR/kWh | Runtime wear cost. |
| `soc_min` | 0 to 50 / 1 | % | Lower SoC limit. |
| `soc_max` | 50 to 100 / 1 | % | Upper SoC limit. |

All numbers are stored in flash and restored at boot (the YAML value is the default).

### Selects

| Key | Options | Description |
|---|---|---|
| `control_mode` | `follow_load`, `plan` | See Control modes. Restored at boot. |

### Switches

| Key | Default | Description |
|---|---|---|
| `enabled` | on | When off both outputs are set to 0. |
| `allow_grid_charge` | off | Allows charging from the grid. |

## Tests

* `test_planner_core.cpp`: host test of the planner (idle at flat price, charging before a price peak, storing a
  PV surplus, SoC limits, timing). Build: `g++ -O2 -std=c++17 -o t test_planner_core.cpp && ./t`.
* `test_battery_planner_default.yaml`: full configuration with template sensors and log-only outputs.

## License

MIT License

Copyright (c) e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and
to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of
the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
