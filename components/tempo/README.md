# tempo

Colour of the EDF **Tempo** day (blue, white, red) for ESPHome, without Home Assistant. It asks the free
[api-couleur-tempo.fr](https://www.api-couleur-tempo.fr) service (no account, no key) for today's and tomorrow's
colour in a background FreeRTOS task and, with a [`battery_planner`](../battery_planner/README.md), selects the
matching price profiles by itself.

## Status

* `esphome config`, code generation and a host syntax check pass; the response parser is unit-tested on a PC
  (`test_tempo_parse.cpp`) with the two real responses of the API of 2026-12-18.
* **Not yet run on hardware.** What is verified of the API: `GET <url>/today` and `GET <url>/tomorrow` return
  `{"dateJour":"2026-12-19","codeJour":1,"periode":"2026-2027","libCouleur":"Bleu"}`. Not verified: what the API
  returns for tomorrow before RTE announces it (the component treats an HTTP 404, an unknown label or `codeJour` 0
  as "not announced yet") and the codes 2 and 3 (the label `Blanc` / `Rouge` is read first, the code 1 / 2 / 3 is
  only a fallback). The service is run by a third party and may change or disappear: the URL is configurable.

## Requirements

* ESP32 with ESP-IDF, `http_request:` (pulls the HTTP client and the TLS certificate bundle) and a `time:`
  component **with the right `timezone`** (the Tempo day is a French local day).
* For the price profiles: a `battery_planner` with a `price_schedule`.

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [tempo, battery_planner, solar_forecast, open_weather]   # battery_planner & co only if used

http_request:

time:
  - platform: sntp
    timezone: Europe/Paris
```

## Configuration

```yaml
tempo:
  id: tempo_day
  planner: planner              # optional: id of the battery_planner hub
  profiles:                     # required with planner: price_schedule profile of each colour
    blue: tempo_bleu
    white: tempo_blanc
    red: tempo_rouge
  update_interval: 30min

text_sensor:
  - platform: tempo
    today:
      name: ${name}_tempo_today
    tomorrow:
      name: ${name}_tempo_tomorrow
    status:
      name: ${name}_tempo_status
```

Without `planner` / `profiles` the component only publishes the colours (useful for any automation).

### Options

| Option | Default | Description |
|---|---|---|
| `planner` | none | Id of a `battery_planner` hub whose price profiles are selected by the colour. |
| `profiles` | none | `blue`, `white`, `red`: id of the `price_schedule` profile to use for each colour. Required with `planner`; checked at validation time. |
| `url` | `https://www.api-couleur-tempo.fr/api/jourTempo` | Base URL; `/today` and `/tomorrow` are appended. |
| `update_interval` | `30min` | Poll period. A request is only sent when a colour is missing: once today's and tomorrow's colours are known, nothing is sent until the date changes. |

## How it works

* Every poll compares the cached colours with the local dates. At midnight yesterday's "tomorrow" becomes
  today's colour without a request. Only the missing colour is requested; a response whose `dateJour` is not the
  expected date is rejected (stale cache) and the last known value is kept.
* After a failure the request is retried after 2 min; while the clock is not set, every 10 s. Tomorrow's colour is
  requested at each poll until RTE has announced it.
* With a `planner`, the colours select the price profiles. The Tempo day runs from `tariff_day_start` (06:00) to
  `tariff_day_start`:
  * from `tariff_day_start` on, `price_profile` = today's colour and `price_profile_next` = tomorrow's colour
    (when known; otherwise it keeps its value);
  * before it (00:00 to 06:00) the tariff day is still yesterday's: the planner keeps its current profile and only
    `price_profile_next` is set to today's colour.
  * At `tariff_day_start` the planner itself moves "next" to "current", so the change at 06:00 does not depend on
    the network. If the ESP boots between 00:00 and 06:00 it keeps the profile stored in flash for the current day.
* The selects `price_profile` / `price_profile_next` of the planner show what is applied; a manual choice is
  overwritten at the next poll.
* The outputs of the planner never depend on the network: if the API is unreachable, the last known profiles stay
  in force.

## Entities

### Text sensors

| Key | Description |
|---|---|
| `today` | `blue`, `white`, `red` or `unknown`. |
| `tomorrow` | `blue`, `white`, `red` or `unknown` (until RTE has announced it, usually during the morning). |
| `status` | `ok`, `ok (tomorrow not announced yet)`, `waiting for time`, `today's colour not available`, `update failed: <reason>`. |

### Switches

| Key | Default | Description |
|---|---|---|
| `follow_tempo` | on (restored after a reboot) | On: the colours select the price profiles of the planner. Off: the planner's profiles are left alone, so you can pick them with its `price_profile` / `price_profile_next` selects (e.g. to simulate a red day) without recompiling. The colours are still read and published. Turning it back on applies the colours at once. Only meaningful when `planner` and `profiles` are set. |

## Tests

* `test_tempo_parse.cpp`: host test of the parser. Build:
  `g++ -std=c++17 -I<ArduinoJson>/src -o t test_tempo_parse.cpp && ./t`.
* `test_tempo_standalone.yaml`: colours only.
* `test_tempo_planner.yaml`: with a `battery_planner` and the Tempo price profiles.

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
