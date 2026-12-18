# open_meteo

Native ESPHome component that computes a **PV production forecast** directly on the ESP, from the
[Open-Meteo](https://open-meteo.com/) weather API (no API key). Each PV string ("plane") is described by its
peak power, tilt and azimuth; the component asks Open-Meteo for the global tilted irradiance on that plane,
converts it to AC power (cell temperature with wind, efficiency, per-string power cap) and sums the planes.

The result is exposed through the provider-agnostic `solar_forecast` interface, so a consumer such as
`battery_planner` can use it with `pv_forecast: <id>` and does not depend on Open-Meteo.

> Open-Meteo is free for non-commercial use (CC BY 4.0 attribution). This component sends one request per
> plane per refresh (2 planes at 15 min = 192 calls/day, far below the free limits).

## Status

* Config validation, the PV model and the JSON parsing are tested on a PC.
* The live Open-Meteo response layout and the `tilt` / `azimuth` URL parameters were written from the
  documentation and **not yet checked against the real API**. First run: set `logger: level: DEBUG` (the URL is
  logged) and check the `status` text sensor.
* Requests run in a dedicated FreeRTOS task (12 kB stack), so the main loop is never blocked. The task uses
  `esp_http_client` directly (with ESPHome's certificate bundle) instead of calling `http_request` from another
  task, because `http_request` is designed for the main loop. Entities are only touched from the main loop.
* ESP32 with the ESP-IDF framework only.
* Expected duration of one refresh cycle is roughly 0.6 to 1.5 s per plane (estimate, not measured): use the
  `request_time` sensor to get the real value on your hardware.

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [open_meteo, solar_forecast]

# Needed so that ESPHome includes the ESP-IDF HTTP client and the TLS certificate bundle.
http_request:

time:
  - platform: homeassistant
```

## Configuration

```yaml
open_meteo:
  id: pv_forecast_provider
  latitude: 43.12
  longitude: 5.93
  update_interval: 15min
  efficiency: 0.93
  auto_calibrate: true
  total_power_sensor: pv_total_power     # optional, measured total PV production (W)
  max_power: 3000                        # optional, cap of the sum (W)
  planes:
    - name: south
      kwp: 1.8
      tilt: 30
      azimuth: 180
      max_power: 1600
      power_sensor: pv_south_power       # optional, measured production of this string (W)
    - name: west
      kwp: 1.2
      tilt: 20
      azimuth: 270
```

### Hub options

| Option | Default | Description |
|---|---|---|
| `latitude`, `longitude` | required | Site position (degrees). |
| `update_interval` | `15min` | Refresh period. |
| `efficiency` | `0.93` | Global system efficiency applied to every plane (inverter, wiring, soiling). Adjustable at runtime with the `efficiency` number. |
| `auto_calibrate` | `true` | Adaptive correction against measured production (see below). |
| `total_power_sensor` | none | Sensor id of the measured PV production (W, must not be a net flow). |
| `max_power` | `0` (no cap) | Cap of the summed AC power (W). |
| `forecast_max_age` | `6h` | After this age the forecast is declared invalid. |
| `forecast_steps` | `192` | Number of 15 min steps requested (192 = 48 h). |
| `interval_end_timestamps` | `true` | Open-Meteo radiation values are averages over the 15 min *before* the timestamp: the start of step 0 is the first timestamp minus one step. Set `false` if you find a 15 min offset against your measurements. |
| `planes` | required | List of 1 to 8 PV strings. |

### Plane options

| Option | Default | Description |
|---|---|---|
| `name` | required | Unique name, used by the `plane_power` sensors. |
| `kwp` | required | Peak power of the string (kWp). |
| `tilt` | required | Panel tilt from horizontal (0 = flat, 90 = vertical). |
| `azimuth` | required | Compass azimuth: 0 = N, 90 = E, 180 = S, 270 = W (converted to Open-Meteo's convention internally). |
| `efficiency` | `1.0` | Extra efficiency factor for this string only (shading, inverter). |
| `max_power` | `0` (no cap) | Cap of this string (W), e.g. a micro-inverter limit; applied before summing. |
| `power_sensor` | none | Optional sensor id of the measured production of this string (W). |

## Model and calibration

`P = kWp · 1000 · (G/1000) · (1 + γ·(Tcell − 25)) · efficiency · k`, with `γ = −0.004 /K` and the Faiman cell
temperature `Tcell = Tamb + G / (25 + 6.84·wind)`.

`k` is the calibration factor, updated every minute by exponential smoothing (α = 0.05, clamped to 0.5–1.5,
only when the modelled power is above 100 W):

* a plane with a `power_sensor` has its own `k`;
* all other planes share a common `k`, computed from `total_power_sensor` minus the measured planes;
* without any sensor, `k = 1` and only the fixed efficiencies apply.

`k` values are stored in flash every 10 min. The forecast vector itself is not stored: a reboot costs one
request per plane.

## Entities

Every entity is optional and declared under its own platform (`sensor:`, `text_sensor:`, `binary_sensor:`,
`number:`, `switch:`) with `platform: open_meteo`. The hub is found automatically (`open_meteo_id` is optional
when there is a single hub). All the usual entity options (`name`, `id`, `icon`, `filters`, ...) apply.

### Sensors

| Key | Unit | Device class / state class | Category | Description |
|---|---|---|---|---|
| `forecast_power` | W | power / measurement | – | Forecast AC power of the current 15 min step: sum of all planes after efficiency, calibration and caps. Published every 30 s and after each refresh. |
| `energy_remaining_today` | kWh | energy | – | Forecast energy from now until local midnight (sum of the remaining steps of today). |
| `energy_tomorrow` | kWh | energy | – | Forecast energy of the next local day. Partial if `forecast_steps` does not cover the whole day. |
| `plane_power` | W | power / measurement | – | List of `{plane: <name>, name: ...}`. Forecast power of one plane for the current step (efficiency, calibration and the plane's `max_power` included). |
| `calibration_factor` | – | – | diagnostic | Common calibration factor `k` applied to the planes without a `power_sensor` (1.0 = model unchanged, range 0.5 to 1.5). |
| `forecast_age` | min | – | diagnostic | Time since the last successful refresh. |
| `request_time` | ms | – | diagnostic | Duration of the last fetch cycle (all planes, measured in the background task). Use it to see the real cost of a refresh on your hardware. |

### Text sensors

| Key | Category | Description |
|---|---|---|
| `status` | diagnostic | Refresh state: `ok`, `waiting for time` (clock not set yet), `update failed` (no forecast yet), `update failed, using previous forecast`, `task not running`, `ESP-IDF only`. Details of a failure are in the log (`WARN`). |

### Binary sensors

| Key | Category | Description |
|---|---|---|
| `forecast_valid` | diagnostic | On while a forecast exists and is younger than `forecast_max_age`. Consumers (e.g. `battery_planner`) fall back to a plain strategy when it is off. |

### Numbers

| Key | Range / step | Category | Description |
|---|---|---|---|
| `efficiency` | 0.5 to 1.2 / 0.01 | config | Global system efficiency (performance ratio) applied to every plane. Changing it rebuilds the forecast immediately. The value is stored in flash and restored at boot (the YAML value is the default). |

### Switches

| Key | Category | Description |
|---|---|---|
| `auto_calibrate` | config | Enables the adaptive calibration against `total_power_sensor` and the planes' `power_sensor`. When off, only the fixed efficiencies apply. Restored at boot, on by default. Turning it off keeps the last learned `k` values out of the forecast; turning it on applies them again. |

## Using the forecast from C++

```cpp
auto *fc = id(pv_forecast_provider);
if (fc->is_forecast_valid()) {
  std::vector<float> w = fc->get_forecast_from(::time(nullptr), 96);  // W per 15 min step, from now
}
```

## Test configuration

See `test_open_meteo_default.yaml`.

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
