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
* The price profiles and their rollover are unit-tested on a PC; the hub integration (persistence, selects,
  `current_price`) has only been validated by `esphome config`, code generation and a host syntax check.
* Not included yet: state-of-health
  tracking, persistence of the learned load profile across reboots, `max_injection_power`.

## Requirements

* ESP32-S3 (any ESP32 with ESP-IDF works; the plan needs well under 100 kB of RAM, PSRAM is not required).
* `time:` (sntp or homeassistant), a **`solar_forecast` hub** declared in the config (PV forecast), two
  `output` of type float, four power sensors.
* Prices: either fixed daily profiles defined in the YAML (`price_schedule`: HP/HC, Tempo colours...), driven by
  the `tempo` component or by two selects, and/or a price vector pushed from Home Assistant with the `set_prices`
  action (spot prices, anything dynamic). The optional load forecast is pushed the same way.

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [battery_planner, solar_forecast, open_weather, tempo]   # tempo only for Tempo contracts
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

### Price profiles (`price_schedule`)

Daily price profiles in **local time** (they need a `time:` component with the right `timezone`). Every
profile must cover the 24 h exactly once; a period may wrap over midnight and `to: "24:00"` means the end of the
day. The configuration is rejected at validation time if periods overlap or leave a gap.

```yaml
battery_planner:
  tariff_day_start: "06:00"       # Tempo days run 06:00 -> 06:00; use "00:00" (default) for a plain HP/HC contract
  price_schedule:
    - id: hp_hc
      periods:
        - { from: "23:00", to: "06:00", price: 0.18 }    # off-peak, wraps over midnight
        - { from: "06:00", to: "23:00", price: 0.22 }
    - id: tempo_bleu
      periods:
        - { from: "22:00", to: "06:00", price: 0.13 }
        - { from: "06:00", to: "22:00", price: 0.16 }
    - id: tempo_rouge
      periods:
        - { from: "22:00", to: "06:00", price: 0.15 }
        - { from: "06:00", to: "22:00", price: 0.71 }
```

Two profiles are active at any time: **`price_profile`** for the current tariff day and
**`price_profile_next`** for the following ones. At each `tariff_day_start` the "next" profile becomes the
current one. The planner uses the current profile until the next tariff day boundary and the "next" profile
afterwards, so a 24 h horizon that crosses 06:00 sees both colours of a Tempo day change. Both are restored
from flash after a reboot (the first profile of the list is the default). Choose them with the two selects,
from Home Assistant, or let the [`tempo`](../tempo/README.md) component do it.

Price priority for each step of the horizon:

1. a price pushed with `set_prices`, as long as the vector covers that step;
2. the active price profile;
3. `default_price`.

Without `price_schedule` the behaviour is unchanged: the pushed vector (its first / last value repeated outside
it) or `default_price`. The prices in the examples are placeholders: use your contract's.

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
| `eta_charge_min`, `eta_charge_span` | `0.72`, `0.22` | Charge efficiency curve `eta(P) = eta_charge_min + eta_charge_span * (P / max_charge_power)^eta_exponent`: `eta_charge_min` at very low power, `eta_charge_min + eta_charge_span` at full power. The sum must not exceed 1. |
| `eta_discharge_min`, `eta_discharge_span` | `0.70`, `0.23` | Same for the discharge efficiency, relative to `max_discharge_power`. |
| `eta_exponent` | `0.35` | Shape of both curves (0.05 to 2): the smaller it is, the faster the efficiency rises with the power. |
| `standby_power` | `25` | Battery own consumption (W). |
| `export_price_ratio` | `0` | Value of an exported kWh as a fraction of the price (0 = exports are worth nothing). |
| `step` | `15min` | Planning step; at least 1 min and a divisor of 24 h. |
| `horizon_steps` | `96` | Planning horizon in steps (96 x 15 min = 24 h). |
| `soc_levels` | `61` | SoC grid points of the DP. |
| `power_levels` | `9` | Power levels per direction (actions = 2 x levels - 1). |
| `default_price` | `0.2001` | Price (EUR/kWh) used when neither `set_prices` nor a price profile gives a price (with a `price_schedule` the pushed vector is not repeated beyond its end). |
| `price_schedule` | none | List of named daily price profiles (`id`, `periods` with `from`, `to`, `price`). See above. |
| `tariff_day_start` | `00:00` | Local time at which a tariff day starts (only used with `price_schedule`). |
| `grid_charge_margin` | `100` | Power (W) above the forecast PV surplus from which a charge counts as grid charging. |
| `update_interval` | `10s` | Control tick: reads the sensors and updates the outputs. The plan itself is recomputed each step, or when prices, forecasts or parameters change. |

## Control modes

* **`follow_load`** (default, the logic validated in the simulator): the plan chooses charge / idle / discharge for
  the current step; the power is then set from the *measured* load and PV: surplus charges the battery, a deficit
  is covered by discharging if the plan discharges. Grid charging happens at the planned power, only when
  `allow_grid_charge` is on.
* **`plan`**: outputs follow the planned power directly (open loop); without `allow_grid_charge` the charge is
  limited to the PV surplus.
* **`self_consumption`**: no planning at all (no plan is computed, so no forecast or price is needed). Every tick
  the measured household balance sets the power: surplus PV charges the battery (up to `p_max_charge`), a deficit
  is covered by discharging (up to `p_max_discharge`), never both. `soc_min` / `soc_max` still apply and
  `allow_grid_charge` is ignored. `plan_valid` is off and `planned_power` is 0 while the mode is active. The battery never charges from the grid, but the component has no loop on the
  grid power: PV that exceeds the charge power, or that arrives when the battery is full, is still exported
  unless the inverter limits it.

Outputs are forced to 0 when the planner is disabled, the time or a sensor is missing, no plan has been computed
yet, or the last plan is older than two steps.

## Actions (Home Assistant)

| Action | Variables | Description |
|---|---|---|
| `set_prices` | `prices: float[]` (EUR/kWh), `start_epoch: int` | One price per step; the first belongs to the step containing `start_epoch`. Beyond the end of the vector the price profile (or, without `price_schedule`, the last value) applies. Not stored: send it again after an ESP reboot. |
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
| `current_price` | EUR/kWh | Price the planner applies now (pushed vector, price profile or default). |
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
| `control_mode` | `follow_load`, `plan`, `self_consumption` | See Control modes. Restored at boot. |
| `price_profile` | ids of `price_schedule` | Profile of the current tariff day. Restored at boot; changes by itself at each tariff day boundary. |
| `price_profile_next` | ids of `price_schedule` | Profile of the following tariff days. Restored at boot. Both need a `price_schedule`. |

### Switches

| Key | Default | Description |
|---|---|---|
| `enabled` | on | When off both outputs are set to 0. |
| `allow_grid_charge` | off | Allows charging from the grid. |

## Tests

* `test_planner_core.cpp`: host test of the planner (idle at flat price, charging before a price peak, storing a
  PV surplus, SoC limits, timing). Build: `g++ -O2 -std=c++17 -o t test_planner_core.cpp && ./t`.
* `test_price_schedule.cpp`: host test of the price profiles (HP/HC, Tempo day boundary at 06:00, rollover, DST
  change, full coverage). Build: `g++ -O2 -std=c++17 -o t test_price_schedule.cpp && ./t`.
* `test_battery_planner_default.yaml`: full configuration with template sensors, log-only outputs, price
  profiles and the selects.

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
