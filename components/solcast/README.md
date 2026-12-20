# solcast

Forecast **provider** for the [`solar_forecast`](../solar_forecast/README.md) hub, based on
[Solcast](https://solcast.com) rooftop sites (free *hobbyist* account or commercial). It plays the same role as the
Home Assistant integration [ha-solcast-solar](https://github.com/BJReplay/ha-solcast-solar), without Home
Assistant: it asks the Solcast API for the PV power forecast of your rooftop sites, spreads the requests over the
day so that the daily quota is never exceeded, and hands the result to the hub. Efficiency, per-string caps,
calibration against your measured production, summation and the user-facing entities (forecast power, energy
today / tomorrow, ...) belong to the hub, so they work exactly as with `open_weather`.

> Solcast hobbyist accounts are free for personal use: up to 2 rooftop sites within 1 km of each other and
> **10 API requests per UTC day** (the oldest accounts kept 50). Every site costs one request per update, so
> 2 sites = 5 updates a day. The forecast of every call covers the next days, so this is enough for planning.

## Status

* `esphome config`, code generation and a host syntax check pass; the response parser, the update schedule and
  the quota arithmetic are unit-tested on a PC (`test_solcast_parse.cpp`, `test_solcast_schedule.cpp`). The flash
  save / restore of the forecast and the ESP-IDF HTTP code are only syntax-checked.
* **Not yet run on hardware and not checked against the live API.** The response layout
  (`{"forecasts":[{"pv_estimate":…,"pv_estimate10":…,"pv_estimate90":…,"period_end":…,"period":"PT30M"}]}`, in kW)
  and the request (`GET https://api.solcast.com.au/rooftop_sites/<id>/forecasts?format=json` with an
  `Authorization: Bearer <key>` header) come from Solcast's documentation. First run: set `logger: level: DEBUG`
  (the URL is logged, never the key) and watch the `status` text sensor.
* The response is read as a stream and the connection is closed as soon as `forecast_hours` of forecast have been
  read: the 7 to 14 days that Solcast sends (up to about 85 kB) are never held in memory.
* Requests run in a dedicated FreeRTOS task (12 kB stack) with `esp_http_client` and ESPHome's certificate
  bundle; entities are only touched from the main loop.
* ESP32 with the ESP-IDF framework only.

## Requirements

* A Solcast account with the rooftop sites created in the [Solcast toolkit](https://toolkit.solcast.com.au)
  (location, tilt, azimuth, capacity). The **API key** is in your account settings, the **resource id** of each
  site (`xxxx-xxxx-xxxx-xxxx`) in its "View site detail" page.
* `http_request:` (pulls the ESP-IDF HTTP client and the TLS certificate bundle) and a `time:` component **with the
  right `timezone`**: the update window is expressed in local time, the quota in UTC.

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [solcast, solar_forecast]

http_request:

time:
  - platform: sntp
    timezone: Europe/Paris
```

## Configuration

```yaml
solcast:
  id: sc
  api_key: !secret solcast_api_key
  sites:
    - plane: south                    # name of a plane of the solar_forecast hub
      resource_id: aaaa-bbbb-cccc-dddd
    - plane: west
      resource_id: eeee-ffff-0000-1111
  api_limit: 10
  first_update_hour: 6
  last_update_hour: 20

solar_forecast:
  id: pv_forecast
  providers: [sc]
  efficiency: 1.0                     # Solcast already includes the losses configured in its toolkit
  forecast_max_age: 24h               # no update at night: keep the last forecast
  planes:
    - name: south                     # same names as the "plane" of the sites above
      kwp: 1.8
      tilt: 30
      azimuth: 180
    - name: west
      kwp: 1.2
      tilt: 20
      azimuth: 270
```

| Option | Default | Description |
|---|---|---|
| `api_key` | required | Solcast API key (use `!secret`). Sent in an `Authorization` header, never logged. |
| `sites` | required | 1 to 8 rooftop sites. Each one has a `plane` (the name of the hub plane it feeds) and a `resource_id`. Every plane of the hub needs exactly one site. |
| `api_limit` | `10` | API requests allowed per UTC day by your account (10 for recent hobbyist accounts, 50 for the oldest, more for commercial plans). |
| `reserved_calls` | `0` | Requests kept for the "update now" button: the schedule does not use them. |
| `first_update_hour`, `last_update_hour` | `6`, `20` | The scheduled updates are spread over this window of the local day (`first` < `last`). |
| `estimate` | `estimate` | `estimate` (central, 50 %), `estimate10` (cloudier than expected, conservative) or `estimate90` (clearer than expected). Same names as the Home Assistant integration. It is the default of the `estimate` select, which then keeps the user's choice in flash. |
| `forecast_hours` | `48` | Hours of forecast kept (24 to 336). The planner needs 24 h; 48 h also covers "energy tomorrow" at any time. |

`kwp`, `tilt` and `azimuth` of the hub planes are **not used** by Solcast (the site settings of the toolkit are):
keep them consistent for the other providers and for documentation.

## How the quota is managed

* `updates per day = (api_limit − reserved_calls) / number of sites`, spread evenly over the window: with the
  defaults and 2 sites, an update every 2 h 48 min between 06:00 and 20:00 local time (never more often than every
  30 min). An update made outside of the window (a reboot at night) simply moves the next one into the window.
* The requests used today are counted per UTC day (Solcast resets its quota at 00:00 UTC) and **kept in flash**,
  so a reboot does not make the component forget what it has already spent. The count is also what refuses an
  update that would exceed `api_limit`. A request counts as soon as Solcast answered it, whatever the answer.
* **The last forecast is kept in flash** (the first 48 h of the three estimates, in watts, for up to 4 sites,
  about 2.3 kB, written once per successful update). After a reboot it is sent to the hub again at once, so a
  reboot costs no API request, provided the data is less than 12 h old and the `sites` (planes and resource ids)
  did not change. Otherwise the component fetches once at start-up, which costs one update; if the quota is
  already used up, the hub has no forecast until 00:00 UTC and `status` says so. The hub's `forecast_age` counts
  from the restore, not from the update that produced the data: `last_update` gives the real time.
* After a failed update the retry is delayed by 15 min, then 30 min, 1 h, 2 h (every attempt that reached Solcast
  counts against the quota). HTTP 429 marks the quota as used up for the rest of the UTC day.
* The "update now" button follows the same rule: it works while the quota allows it.

## Entities

### Sensors

| Key | Unit | Category | Description |
|---|---|---|---|
| `request_time` | ms | diagnostic | Duration of the last fetch cycle (all sites, measured in the background task). |
| `api_calls_used` | – | diagnostic | API requests made today (UTC day), as counted by the component. |
| `api_calls_remaining` | – | diagnostic | `api_limit` minus the requests used today. |

### Text sensors

| Key | Category | Description |
|---|---|---|
| `status` | diagnostic | `ok`, `waiting for time`, `daily API limit reached (n/limit), resumes at 00:00 UTC`, `no Solcast site for plane '<name>'`, `no API key`, `not attached to a solar_forecast hub`, `task not running`, or `update failed: <plane>: <reason>` (`HTTP 403 (API key refused)`, `HTTP 404 (unknown rooftop site id)`, `HTTP 429 …`, `gap in the forecast`, …). |
| `last_update` | diagnostic | Local date and time of the last successful update. |
| `next_update` | diagnostic | Local date and time of the next scheduled update (or of the next retry). |

### Selects

| Key | Category | Description |
|---|---|---|
| `estimate` | config | `estimate`, `estimate10` or `estimate90`. The three estimates come with every update, so a change is applied at once without any API request. Kept in flash. |

### Buttons

| Key | Description |
|---|---|
| `update_now` | Fetches the forecast now, outside of the schedule (still limited by the daily quota). |

## Differences with the Home Assistant integration

Same idea (API key, up to 2 sites, quota-aware spreading of the updates over the day, `estimate` / `estimate10` /
`estimate90` chosen at runtime, "update now"). Not included here: the sunrise / sunset based window (a fixed local-time window is
used), several API keys, the "estimated actuals" calls (the hub calibrates against your measured production
instead, for free), and the dampening factors (same reason: use `auto_calibrate`).

## Files

* `test_solcast_parse.cpp`: host test of the parser. Build:
  `g++ -std=c++17 -I<ArduinoJson>/src -o t test_solcast_parse.cpp && ./t`.
* `test_solcast_schedule.cpp`: host test of the schedule and quota arithmetic. Build:
  `g++ -std=c++17 -o t test_solcast_schedule.cpp && ./t`.
* `test_solcast_default.yaml`: two sites, the hub, and every entity.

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
