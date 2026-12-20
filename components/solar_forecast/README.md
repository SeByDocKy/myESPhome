# solar_forecast

Hub that turns one or more **forecast providers** (`open_weather`, `solcast`, later `forecast_solar`, ...) into a single,
provider-independent PV forecast. It owns the PV planes, merges the providers with an automatic fallback,
calibrates the model against your measured production and publishes the entities. Consumers such as
`battery_planner` only need the hub's id (`pv_forecast: <id>`).

```
open_weather ──┐
solcast ───────┼──▶ solar_forecast (hub) ──▶ battery_planner
(any provider) ┘      planes, fallback, calibration, entities
```

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [open_weather, solar_forecast]
```

## Configuration

```yaml
open_weather:
  id: om
  latitude: 43.12
  longitude: 5.93

solar_forecast:
  id: pv_forecast
  providers: [om]                 # priority order: next one is used if the previous has no valid data
  efficiency: 0.93
  auto_calibrate: true
  total_power_sensor: pv_total_power   # optional, measured total PV production (W)
  max_power: 3000                      # optional, cap of the sum (W)
  forecast_max_age: 6h
  planes:
    - name: south
      kwp: 1.8
      tilt: 30
      azimuth: 180
      max_power: 1600
      power_sensor: pv_south_power     # optional, measured production of this string (W)
    - name: west
      kwp: 1.2
      tilt: 20
      azimuth: 270
```

### Hub options

| Option | Default | Description |
|---|---|---|
| `providers` | required | List of provider ids, in priority order. The first one with data younger than `forecast_max_age` is used. |
| `planes` | required | List of 1 to 8 PV strings (below). |
| `efficiency` | `0.93` | Global system efficiency applied to every plane (inverter, wiring, soiling). Adjustable at runtime with the `efficiency` number. |
| `auto_calibrate` | `true` | Adaptive correction against measured production (see Calibration). |
| `total_power_sensor` | none | Sensor id of the measured PV production (W, must not be a net flow). |
| `max_power` | `0` (no cap) | Cap of the summed AC power (W). |
| `forecast_max_age` | `6h` | A provider's data older than this is ignored (fallback to the next provider, or invalid forecast). With [`solcast`](../solcast/README.md), whose daily quota allows no update at night, use `24h`. |

### Plane options

| Option | Default | Description |
|---|---|---|
| `name` | required | Unique name, used by the `plane_power` sensors. |
| `kwp` | required | Peak power of the string (kWp). |
| `tilt` | required | Panel tilt from horizontal (0 = flat, 90 = vertical). |
| `azimuth` | required | Compass azimuth: 0 = N, 90 = E, 180 = S, 270 = W. |
| `efficiency` | `1.0` | Extra efficiency factor for this string only (shading, inverter). |
| `max_power` | `0` (no cap) | Cap of this string (W), e.g. a micro-inverter limit; applied before summing. |
| `power_sensor` | none | Optional sensor id of the measured production of this string (W). |

## Calibration

The raw forecast of each plane is multiplied by `efficiency · plane efficiency · k`. `k` is updated every minute
by exponential smoothing (alpha = 0.05, clamped to 0.5 to 1.5, only when the modelled power is above 100 W):

* a plane with a `power_sensor` has its own `k`;
* all other planes share a common `k`, computed from `total_power_sensor` minus the measured planes;
* without any sensor, `k = 1` and only the fixed efficiencies apply.

`k` values are stored in flash every 10 min and are independent of the provider, so they survive a fallback.

## Entities

Every entity is optional and declared under its own platform with `platform: solar_forecast`.

### Sensors

| Key | Unit | Device class / state class | Category | Description |
|---|---|---|---|---|
| `forecast_power` | W | power / measurement | – | Forecast AC power of the current step: sum of all planes after efficiency, calibration and caps. Published every 30 s and after each refresh. |
| `energy_remaining_today` | kWh | energy | – | Forecast energy from now until local midnight. |
| `energy_tomorrow` | kWh | energy | – | Forecast energy of the next local day (partial if the providers' horizon is shorter). |
| `plane_power` | W | power / measurement | – | List of `{plane: <name>, name: ...}`: forecast power of one plane for the current step (efficiency, calibration and the plane's `max_power` included). |
| `calibration_factor` | – | – | diagnostic | Common calibration factor `k` of the planes without a `power_sensor` (1.0 = model unchanged). |
| `forecast_age` | min | – | diagnostic | Age of the data of the active provider. |

### Text sensors

| Key | Category | Description |
|---|---|---|
| `status` | diagnostic | `ok (<provider>)`, or `no valid forecast; <provider>: <last error>`. |
| `active_provider` | diagnostic | Provider currently used (`none` if there is no valid forecast). |

### Binary sensors

| Key | Category | Description |
|---|---|---|
| `forecast_valid` | diagnostic | On while a provider has data younger than `forecast_max_age`. Consumers fall back to a plain strategy when it is off. |

### Numbers

| Key | Range / step | Category | Description |
|---|---|---|---|
| `efficiency` | 0.5 to 1.2 / 0.01 | config | Global efficiency, applied immediately. Stored in flash and restored at boot (the YAML value is the default). |

### Switches

| Key | Category | Description |
|---|---|---|
| `auto_calibrate` | config | Enables the adaptive calibration. When off, only the fixed efficiencies apply. Restored at boot, on by default. |

## For consumers (C++)

```cpp
auto *fc = id(pv_forecast);   // solar_forecast::SolarForecastSource
if (fc->is_forecast_valid()) {
  std::vector<float> w = fc->get_forecast_from(::time(nullptr), 96);  // W per step, from now
}
```

## For provider authors

A provider inherits `solar_forecast::SolarProvider`, reads the plane list with `planes()` and calls
`submit(ProviderResult&&)` from the main loop: one raw power vector (W per step, before efficiency and
calibration) and the start epoch per plane, the step in seconds and `ok`/`error`. Slow work (HTTP) should run in
its own task. See `open_weather` for a complete example. Unit tests of the hub's maths:
`test_forecast_math.cpp`.

## Test configuration

See `test_solar_forecast_default.yaml`.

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
