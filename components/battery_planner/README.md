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
from Home Assistant, let the [`tempo`](../tempo/README.md) component do it, or use the `choose_tarification` select
(see below), which sets both for you.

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

The `control_mode` select chooses how the outputs are driven. The three modes share the same inputs and limits, and
differ in how much they trust the plan.

**Common to all modes**

* Every control tick (`update_interval`, 10 s by default) the hub reads the sensors and computes the household
  load as `load = grid + PV - battery` (W, clamped at 0). The balance `net = load - PV` is positive for a deficit
  and negative for a PV surplus.
* The outputs are fractions of `p_max_charge` / `p_max_discharge`, and are never active together.
* `soc_min` and `soc_max` are enforced on top of everything: charging stops within 0.5 % of `soc_max`, discharging
  within 0.5 % of `soc_min`.
* The dynamic programming plan (`follow_load` and `plan` only) is recomputed at each new step, and whenever the
  prices, the forecasts or the parameters change. It gives, for the current step, one action: charge at some
  power, discharge at some power, or idle.
* The selected mode is kept in flash. Changing it triggers a new plan at once.

```mermaid
flowchart LR
  S["Sensors: grid, PV, battery, SoC"] --> L["load = grid + PV - battery"]
  F["Prices, PV forecast, learned load profile"] --> DP["DP plan, 24 h, recomputed at each step"]
  L --> M{"control_mode"}
  DP --> M
  M -->|follow_load| A["plan = strategy, measured values = power"]
  M -->|plan| B["plan = power, open loop"]
  M -->|self_consumption| C["measured balance only, DP not started"]
  A --> G["SoC limits"]
  B --> G
  C --> G
  G --> O["charge and discharge outputs, 0 to 1"]
```

| Mode | Uses the plan | PV surplus | Discharge | Grid charging | Needs prices and forecasts |
|---|---|---|---|---|---|
| `follow_load` | to decide discharge and grid charging | always stored | only if planned, and never above the measured deficit | planned power, if `allow_grid_charge` | yes |
| `plan` | yes, as it is | charge limited to it, unless `allow_grid_charge` | planned power | planned power, if `allow_grid_charge` | yes |
| `self_consumption` | no | always stored | always, up to the measured deficit | never | no |

### `follow_load` (default)

The logic validated in the simulator. The plan is a *strategy* (when to discharge, when to charge from the grid);
the power itself is set from the measured values, so a forecast error does not turn into grid import or export.

Each tick, with `real = measured load - measured PV` (> 0 = deficit):

1. `real < 0` (PV surplus): the battery charges with the surplus, `min(-real, p_max_charge)`, whatever the plan
   says. If the plan asks for a grid charge (see below), the charge is the larger of this value and the planned
   power.
2. `real >= 0` and the plan asks for a grid charge: the battery charges at the planned power.
3. `real >= 0`, no grid charge, and the plan discharges: the battery discharges `min(real, p_max_discharge)`, that
   is, only what the house needs, so nothing is injected.
4. Otherwise the battery stays idle. This includes a planned charge that is not allowed (`allow_grid_charge` off).

```mermaid
flowchart TD
  A["real = measured load - measured PV"] --> B{"PV surplus, real below 0"}
  B -->|yes| C["charge = min of surplus and p_max_charge"]
  C --> D{"plan asks a grid charge"}
  D -->|yes| E["charge = max of charge and planned power"]
  D -->|no| Z["end of tick"]
  E --> Z
  B -->|no| F{"plan asks a grid charge"}
  F -->|yes| G["charge = planned power"]
  F -->|no| H{"plan discharges"}
  H -->|yes| I["discharge = min of real and p_max_discharge"]
  H -->|no| J["idle"]
  G --> Z
  I --> Z
  J --> Z
```

A planned charge counts as a **grid charge** when `allow_grid_charge` is on and the planned charge power exceeds
the forecast PV surplus of the step by more than `grid_charge_margin`. A planned charge that the forecast PV can
supply is not a grid charge: it is covered by case 1 with the real surplus.

In practice: the PV surplus is always stored, the battery is kept for the hours the plan finds most valuable
(for example the expensive evening), and it is charged from the grid in cheap hours only if you allow it.

### `plan`

Open loop: the outputs follow the planned power of the current step directly, computed from the *forecast* load
and PV. Nothing is corrected from the measurements, so a forecast error shows up as grid import or export.

* The charge is the planned charge. Without `allow_grid_charge` it is limited to the measured PV surplus,
  `min(planned charge, max(0, PV - load))`.
* The discharge is the planned discharge. It is not limited to the measured load, so if the real load is lower than
  forecast the battery can inject into the grid.

```mermaid
flowchart TD
  A["planned charge and discharge of the step, from the forecasts"] --> B{"allow_grid_charge"}
  B -->|on| C["charge = planned charge"]
  B -->|off| D["charge = min of planned charge and measured PV surplus"]
  A --> E["discharge = planned discharge, not limited by the measured load"]
```

This mode is mostly useful to look at what the planner would do, or when the battery cannot follow a fast changing
setpoint and a smooth, forecast-based power is wanted. For normal operation `follow_load` is safer.

### `self_consumption`

No planning at all: the DP is not even started, so no forecast, price profile or price schedule is needed, and the
mode keeps working when they are missing. Each tick the measured balance alone sets the power:

* `net < 0` (PV surplus): charge `min(-net, p_max_charge)`;
* `net > 0` (deficit): discharge `min(net, p_max_discharge)`;
* otherwise idle.

```mermaid
flowchart TD
  A["net = measured load - measured PV"] --> B{"sign of net"}
  B -->|surplus| C["charge = min of surplus and p_max_charge"]
  B -->|deficit| D["discharge = min of deficit and p_max_discharge"]
  B -->|zero| E["idle"]
```

`soc_min` / `soc_max` apply, `allow_grid_charge` is ignored (the battery never charges from the grid), and
`plan_valid` is off with `planned_power` at 0 while the mode is active. The load profile keeps being learned, so a
later return to another mode starts from an up-to-date profile. On that return no parameter has to be restored (the
mode changes none of them): the old plan is discarded and a new one is computed at once, and the outputs stay at 0
until it is ready, a few seconds at most.

There is no loop on the grid power: PV that exceeds the charge power, or that arrives when the battery is full, is
still exported unless the inverter limits it. So this is self-consumption, not a strict zero injection.

### Worked examples

Battery power in kW, positive = charge, negative = discharge, SoC in the middle of its window, `allow_grid_charge`
on, no limit reached. "Grid" is the resulting import (+) or export (-).

| Situation (plan = what the DP decided for this step) | `follow_load` | `plan` | `self_consumption` |
|---|---|---|---|
| **A.** Evening, load 0.5, PV 0. The plan discharges 2.4. | -0.5, grid 0 | -2.4, grid -1.9 | -0.5, grid 0 |
| **B.** Forecast was cloudy: the plan discharges 0.3. In fact PV is 1.8 and the load 0.3. | +1.5, grid 0 | -0.3, grid -1.8 | +1.5, grid 0 |
| **C.** Cheap night, load 0.4, PV 0. The plan charges 2.4 from the grid. | +2.4, grid +2.8 | +2.4, grid +2.8 | -0.4, grid 0 |
| **D.** Late afternoon, load 1.0, PV 0. The plan keeps the energy for the expensive evening (idle). | 0, grid +1.0 | 0, grid +1.0 | -1.0, grid 0 |

Reading the table: `follow_load` and `plan` agree when the forecast is right (C, D); `plan` injects when it is wrong
(A, B); `self_consumption` always covers the house and stores the surplus (A, B, D), but it never uses the
planned strategy (C, D): it neither charges at night nor keeps energy for later.

### When the outputs are forced to 0

Both outputs are set to 0 when the planner is disabled (`enabled` off), when the time or a sensor is missing, and, in
`follow_load` and `plan` only, when no plan has been computed yet or the last plan is older than two steps.
`self_consumption` needs only the time and the sensors.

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
| `choose_tarification` | `flat`, `offpeak`, and `tempo` if `tempo_switch` is given | Chooses the tariff and sets `price_profile` / `price_profile_next` for you. See below. Restored at boot. |

#### `choose_tarification`

```yaml
select:
  - platform: battery_planner
    choose_tarification:
      name: ${name}_choose_tarification
      flat_profile: flat          # price_schedule profile used by "flat"
      offpeak_profile: hp_hc      # price_schedule profile used by "offpeak"
      tempo_switch: follow_tempo_switch   # optional: id of the follow_tempo switch of the tempo component

switch:
  - platform: tempo
    follow_tempo:
      id: follow_tempo_switch
      name: ${name}_follow_tempo
```

* **`flat`, `offpeak`**: both profiles are set to the profile of the option, once. Nothing touches them again, so
  you can still pick another profile by hand with the two selects above (for example to simulate a red day) until
  you choose a tariff again. If `tempo_switch` is given it is switched off.
* **`tempo`** (only with `tempo_switch`): the switch is switched on and the colours of the day choose the profiles
  (see the [`tempo`](../tempo/README.md) component).
* The select follows the switch: if `follow_tempo` is turned on or off elsewhere, the select shows `tempo`, or the
  last fixed tariff.
* It does not need the `tempo` component: without `tempo_switch` it is a simple `flat` / `offpeak` choice.
* At the first boot the profiles are set from the default choice (`tempo` with a switch, otherwise `flat`); at the
  next boots the choice is only restored, and the planner restores its own profiles.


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
