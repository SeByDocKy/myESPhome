# teleinfo (with active power estimation)

ESPHome component reading the French **Linky** TIC (téléinfo) output, in standard or historical mode.
It is the official `teleinfo` component (hub + `sensor` + `text_sensor` platforms) extended with an optional
**power estimation** block that provides:

* an estimated **cos φ**,
* a first estimate of the **active power** (`P = S × cos φ`),
* a second, independent estimate of the **active power** from the Wh index edges (`P = 3600 / Δt`).

A consumer Linky never publishes the instantaneous active power, only the apparent power (`SINSTS` in standard
mode, `PAPP` in historical mode) and the active energy index (`EAST`, `BASE`, …). The estimators rebuild an
approximation of the active power from these two values.

The cos φ principle (ratio between the Wh increments and the VAh integrated over the same time, smoothed per
load level) comes from the Tasmota teleinfo driver by Nicolas Bernaerts. The code here is an independent
re-implementation of that principle, with a few changes (see *How it works*).

## Configuration

```yaml
uart:
  id: uart_linky
  rx_pin: GPIO16
  baud_rate: 9600        # 1200 in historical mode
  data_bits: 7
  parity: EVEN
  stop_bits: 1

teleinfo:
  id: linky_hub
  uart_id: uart_linky
  historical_mode: false
  update_interval: 10s   # publication period of the regular tag sensors
  power_estimation:      # optional, enables the estimators
    default_cosphi: 0.85
    cosphi_samples: 12
    cosphi_min_energy: 4
```

### Hub options

| Option | Default | Description |
|---|---|---|
| `historical_mode` | `false` | Historical TIC (1200 baud) instead of standard TIC (9600 baud) |
| `update_interval` | `60s` | Publication period of the regular tag sensors |
| `power_estimation` | *(absent)* | Enables the estimators. See below |

### `power_estimation` options

| Option | Default | Description |
|---|---|---|
| `apparent_power_tag` | `SINSTS` (`PAPP` in historical mode) | Tag holding the instantaneous apparent power, in VA |
| `energy_tags` | `[EAST]` (`[BASE]` in historical mode) | Active energy index tag(s), in Wh. Several tags are summed (e.g. `[HCHC, HCHP]`) |
| `subscribed_power` | from the TIC | Subscribed apparent power in VA (1000–36000). When omitted it is read from `PREF`/`PCOUP` (standard) or `ISOUSC` × 200 V (historical) |
| `default_cosphi` | `0.85` | Initial cos φ, used until the first measurements are available |
| `cosphi_samples` | `12` | Number of samples averaged by the cos φ estimator (2–12) |
| `cosphi_min_energy` | `4` | Active energy (Wh) to count before a cos φ sample is taken (1–20). Larger = less noise, slower response |

**Important:** when `power_estimation` is present the hub reads **every** frame (about one per second) instead
of one frame per `update_interval`, because the estimators need the full time resolution. The regular tag
sensors keep their `update_interval` publication period; the estimator sensors are updated at every frame.

## Entities

### Sensors

Estimator sensors are regular `teleinfo` sensors using a virtual `tag_name`. Units, device class, state class
and precision are filled in automatically.

| Tag name | Unit | Description |
|---|---|---|
| `cosphi` | – | Estimated cos φ (0–1) |
| `active_power_cosphi` | W | Estimated active power, `P = S × cos φ` |
| `active_power_edge` | W | Estimated active power from the Wh index increments, `P = 3600 / Δt` |

All the other tags (`SINSTS`, `EAST`, `IRMS1`, …) work exactly as in the official component.

### Text sensors

No new text sensor. Text tags (`ADSC`, `LTARF`, …) work as in the official component.

## How it works

### cos φ estimator (`cosphi`, `active_power_cosphi`)

1. At every frame, the apparent energy `ΔVAh = S × Δt` is accumulated. `Δt` is the frame period averaged over
   the last 16 frames, to remove the jitter of the loop.
2. When at least `cosphi_min_energy` Wh have been counted by the meter, `cos φ = ΔWh / ΔVAh` is a new sample and
   the accumulators are reset.
3. While the window is still open, the true active energy is known to be lower than `ΔWh + 1`, which gives an
   upper bound for cos φ. It is used to pull the estimate down quickly when the load drops, never to raise it.
4. The load range (0 to the subscribed power) is divided in 20 pages. Samples are averaged over a sliding window
   of `cosphi_samples`. When the load moves to another page, the window is re-initialised with the last cos φ
   learned for that page, so a load step does not carry the cos φ of the previous load.

Compared with the original Tasmota driver, samples are not clamped to 1 individually (the mean is), and the
sample window is at least `cosphi_min_energy` Wh long. Without that, the 1 Wh quantisation of the index biases
the result low above ~1 kW.

### Edge estimator (`active_power_edge`)

Each time the Wh index increments, the elapsed time since the previous increment gives the mean active power
over that interval. Between two increments the value can only decrease (it uses the time elapsed so far when it
is longer than the last interval). It does not use the apparent power at all.

Its resolution is limited by the 1 Wh quantisation and by the 1 s frame period: it is accurate at low power
(a 300 W load increments every 12 s) and noisy at high power (at 1.5 kW an increment comes every 2–3 frames).
It is best used as a cross-check, or when the load is small, for instance around zero-injection set points.

## Limitations

* Consumption only. When the meter injects, `SINSTS` is 0 and the index does not increase, so both estimators
  give 0 W: they never output a negative power.
* Single power value: three-phase meters are handled through the total (`SINSTS`/`PAPP`), not per phase.
* The cos φ estimate needs some time to converge after boot (the first samples are discarded and the window
  starts at `default_cosphi`). Expect a few minutes with a loaded line.
* Frames with a missing apparent power or energy tag, or a gap of more than 10 s, restart the accumulation.
* Reading every frame keeps the hub busy: do not use `update_interval` to reduce the load when estimation is enabled.

## Validation

`tests/test_power_estimator.cpp` (at the root of the package) compiles on any host with `g++` and runs the
estimator against a synthetic Linky (integer VA and Wh index, ±12 ms frame jitter). Mean absolute error on
the active power, in W, after settling:

| Scenario | S taken as P | Fixed cos φ 0.85 | `active_power_cosphi` | `active_power_edge` |
|---|---|---|---|---|
| 1500 W, cos φ 0.90 | 166.7 | 83.3 | 6.9 | 299.2 |
| 300 W, cos φ 0.70 | 128.6 | 64.3 | 0.2 | 0.7 |
| 2 kW heater cycling over a 250 W cos φ 0.6 background | 92.2 | 215.5 | 11.1 | 479.9 |
| Mixed household | 25.6 | 36.2 | 11.5 | 33.1 |
| Standby 30 W, cos φ 0.5 | 30.0 | 21.0 | 0.0 | 0.0 |

These are simulated loads with a constant cos φ per load; real appliances are noisier. The component was also
built for the ESPHome `host` platform and fed with synthetic standard-mode frames through a pseudo-terminal.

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
