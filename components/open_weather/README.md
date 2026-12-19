# open_weather

Forecast **provider** for the [`solar_forecast`](../solar_forecast/README.md) hub. It fetches the global tilted
irradiance of every PV plane of the hub from [Open-Meteo](https://open-meteo.com/) (no API key) and converts it to
raw DC power (cell temperature with wind, temperature coefficient). Efficiency, per-string caps, calibration,
summation and all the user-facing entities belong to the hub.

> Open-Meteo is free for non-commercial use (CC BY 4.0 attribution). One request per plane per refresh:
> 2 planes at 15 min = 192 calls/day, far below the free limits.

## Status

* Config validation, the PV model and the JSON parsing are tested on a PC.
* The live Open-Meteo response layout and the `tilt` / `azimuth` URL parameters were written from the
  documentation and **not yet checked against the real API**. First run: set `logger: level: DEBUG` (the URL is
  logged) and watch the `status` text sensor.
* Requests run in a dedicated FreeRTOS task (12 kB stack), so the main loop is never blocked. The task uses
  `esp_http_client` directly (with ESPHome's certificate bundle) instead of calling `http_request` from another
  task, because `http_request` is designed for the main loop. Entities are only touched from the main loop.
* ESP32 with the ESP-IDF framework only.
* A refresh cycle is expected to take roughly 0.6 to 1.5 s per plane (estimate, not measured): use the
  `request_time` sensor to read the real value.

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [open_weather, solar_forecast]

http_request:   # makes ESPHome include the ESP-IDF HTTP client and the TLS certificate bundle

time:
  - platform: sntp
```

## Configuration

```yaml
open_weather:
  id: om
  latitude: 43.12
  longitude: 5.93
  update_interval: 15min

solar_forecast:        # the hub: planes, calibration, entities (see its README)
  providers: [om]
  planes:
    - name: south
      kwp: 1.8
      tilt: 30
      azimuth: 180
```

| Option | Default | Description |
|---|---|---|
| `latitude`, `longitude` | required | Site position (degrees). |
| `update_interval` | `15min` | Refresh period. Open-Meteo data has a 15 min resolution and the models update every 1 to 3 hours: a shorter period brings nothing. Keep the hub's `forecast_max_age` well above it. |
| `forecast_steps` | `192` | Number of 15 min steps requested (192 = 48 h). |
| `interval_end_timestamps` | `true` | Open-Meteo radiation values are averages over the 15 min *before* their timestamp, so the start of step 0 is the first timestamp minus one step. Set `false` if you see a 15 min offset against your measurements. |

The planes (kWp, tilt, azimuth) come from the hub. The compass azimuth (0 = N, 90 = E, 180 = S, 270 = W) is
converted to Open-Meteo's convention (0 = S, -90 = E, 90 = W) internally.

## Model

`P = kWp · 1000 · (G/1000) · (1 + γ·(Tcell − 25))`, with `γ = −0.004 /K` and the Faiman cell temperature
`Tcell = Tamb + G / (25 + 6.84·wind)`. The hub then applies efficiency, calibration and caps.

## Entities

### Sensors

| Key | Unit | Category | Description |
|---|---|---|---|
| `request_time` | ms | diagnostic | Duration of the last fetch cycle (all planes, measured in the background task). |

### Text sensors

| Key | Category | Description |
|---|---|---|
| `status` | diagnostic | `ok`, `waiting for time`, `not attached to a solar_forecast hub`, `task not running`, or `update failed: <plane>: <reason>`. |

## Test configuration

See `test_open_weather_default.yaml`.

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
