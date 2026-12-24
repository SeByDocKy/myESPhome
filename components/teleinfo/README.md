# teleinfo (with active power estimation)

ESPHome component reading the French **Linky** TIC (téléinfo) output, in standard or historical mode.
It is the official `teleinfo` component (hub + `sensor` + `text_sensor` platforms) extended with an optional
**power estimation** block that provides:

* an estimated **cos φ**,
* a first estimate of the **active power** (`P = S × cos φ`),
* a second, independent estimate of the **active power** from the Wh index edges (`P = 3600 / Δt`),
* a third, **signed** estimate (`active_power_fusion`) that merges the two and goes negative when the meter reports 0 VA.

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
    fusion_tau: 20s
    fusion_max_gain: 3.0
    fusion_injection_power: 60.0
    fusion_min_power: 15.0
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
| `fusion_tau` | `20s` | Time constant of the apparent power low-pass filter of the fusion estimator (1 s–10 min) |
| `fusion_max_gain` | `3.0` | Upper bound of the S/P gain applied to the fast variations of S (1–10) |
| `fusion_injection_power` | `60.0` | Power (W, reported as negative) published while the meter reports 0 VA (0–5000) |
| `fusion_min_power` | `15.0` | Floor (W) applied to the edge level in the fusion estimator (1–500) |

**Important:** when `power_estimation` is present the hub reads **every** frame (about one per second) instead
of one frame per `update_interval`, because the estimators need the full time resolution. The regular tag
sensors keep their `update_interval` publication period; the estimator sensors are updated at every frame.

## Entities

All entities use the `teleinfo` platform (`sensor` or `text_sensor`) with the tag name as `tag_name`. Tags that the
meter does not send simply stay unavailable. Unit, device class, state class and precision are filled in
automatically for known tags. Tags marked *three-phase* or *producer* only exist on the corresponding meters.

### Sensors

#### Estimators (virtual tags, any mode)

Require the `power_estimation:` block of the hub. Published at every frame (about 1 s).

| Tag name | Unit | Description |
|---|---|---|
| `cosphi` | – | Estimated cos φ (0–1) |
| `active_power_cosphi` | W | Estimated active power, P = S × cos φ |
| `active_power_edge` | W | Estimated active power from the Wh index edges, P = 3600 / Δt |
| `active_power_fusion` | W | Signed estimated active power: edge level + fast variations of S; `-fusion_injection_power` while `SINSTS` is 0 |
| `frame_period` | s | Diagnostic: time between the last two TIC frames (about 1 s on a healthy link) |
| `crc_errors` | | Diagnostic: number of TIC groups rejected because of a bad checksum since boot |
| `lost_frames` | | Diagnostic: number of truncated frames (end of frame lost, buffer overflow) since boot |
| `estimator_restarts` | | Diagnostic: number of times the estimators had to restart (gap longer than 60 s, index going backwards) |

#### Standard mode

| Tag name | Unit | Description |
|---|---|---|
| `VTIC` | – | TIC version |
| `NTARF` | – | Current supplier tariff index |
| `NJOURF` | – | Current provider calendar day number |
| `NJOURF+1` | – | Next provider calendar day number |
| `RELAIS` | – | Relay status (bit field, 9 bits) |
| `EAST` | Wh | Total active energy withdrawn |
| `EASF01` | Wh | Active energy withdrawn, supplier index 1 |
| `EASF02` | Wh | Active energy withdrawn, supplier index 2 |
| `EASF03` | Wh | Active energy withdrawn, supplier index 3 |
| `EASF04` | Wh | Active energy withdrawn, supplier index 4 |
| `EASF05` | Wh | Active energy withdrawn, supplier index 5 |
| `EASF06` | Wh | Active energy withdrawn, supplier index 6 |
| `EASF07` | Wh | Active energy withdrawn, supplier index 7 |
| `EASF08` | Wh | Active energy withdrawn, supplier index 8 |
| `EASF09` | Wh | Active energy withdrawn, supplier index 9 |
| `EASF10` | Wh | Active energy withdrawn, supplier index 10 |
| `EASD01` | Wh | Active energy withdrawn, distributor index 1 |
| `EASD02` | Wh | Active energy withdrawn, distributor index 2 |
| `EASD03` | Wh | Active energy withdrawn, distributor index 3 |
| `EASD04` | Wh | Active energy withdrawn, distributor index 4 |
| `EAIT` | Wh | Total active energy injected |
| `ERQ1` | varh | Reactive energy, quadrant 1 |
| `ERQ2` | varh | Reactive energy, quadrant 2 |
| `ERQ3` | varh | Reactive energy, quadrant 3 |
| `ERQ4` | varh | Reactive energy, quadrant 4 |
| `IRMS1` | A | RMS current, phase 1 |
| `IRMS2` | A | RMS current, phase 2 |
| `IRMS3` | A | RMS current, phase 3 |
| `URMS1` | V | RMS voltage, phase 1 |
| `URMS2` | V | RMS voltage, phase 2 |
| `URMS3` | V | RMS voltage, phase 3 |
| `UMOY1` | V | Average voltage over the last 10 min, phase 1 |
| `UMOY2` | V | Average voltage over the last 10 min, phase 2 |
| `UMOY3` | V | Average voltage over the last 10 min, phase 3 |
| `PREF` | kVA | Reference power (subscribed power) |
| `PCOUP` | kVA | Cut-off power |
| `SINSTS` | VA | Instantaneous apparent power withdrawn (all phases) |
| `SINSTS1` | VA | Instantaneous apparent power withdrawn, phase 1 |
| `SINSTS2` | VA | Instantaneous apparent power withdrawn, phase 2 |
| `SINSTS3` | VA | Instantaneous apparent power withdrawn, phase 3 |
| `SMAXSN` | VA | Maximum apparent power withdrawn today (all phases) |
| `SMAXSN1` | VA | Maximum apparent power withdrawn today, phase 1 |
| `SMAXSN2` | VA | Maximum apparent power withdrawn today, phase 2 |
| `SMAXSN3` | VA | Maximum apparent power withdrawn today, phase 3 |
| `SMAXSN-1` | VA | Maximum apparent power withdrawn yesterday (all phases) |
| `SMAXSN1-1` | VA | Maximum apparent power withdrawn yesterday, phase 1 |
| `SMAXSN2-1` | VA | Maximum apparent power withdrawn yesterday, phase 2 |
| `SMAXSN3-1` | VA | Maximum apparent power withdrawn yesterday, phase 3 |
| `SINSTI` | VA | Instantaneous apparent power injected |
| `SMAXIN` | VA | Maximum apparent power injected today |
| `SMAXIN-1` | VA | Maximum apparent power injected yesterday |
| `CCASN` | W | Active power withdrawn, load curve point N |
| `CCASN-1` | W | Active power withdrawn, load curve point N-1 |
| `CCAIN` | W | Active power injected, load curve point N |
| `CCAIN-1` | W | Active power injected, load curve point N-1 |

#### Historical mode

| Tag name | Unit | Description |
|---|---|---|
| `ISOUSC` | A | Subscribed intensity |
| `BASE` | Wh | Index, base tariff |
| `HCHC` | Wh | Index, off-peak hours |
| `HCHP` | Wh | Index, peak hours |
| `EJPHN` | Wh | Index, normal hours (EJP) |
| `EJPHPM` | Wh | Index, mobile peak hours (EJP) |
| `BBRHCJB` | Wh | Index, off-peak hours, blue day (Tempo) |
| `BBRHPJB` | Wh | Index, peak hours, blue day (Tempo) |
| `BBRHCJW` | Wh | Index, off-peak hours, white day (Tempo) |
| `BBRHPJW` | Wh | Index, peak hours, white day (Tempo) |
| `BBRHCJR` | Wh | Index, off-peak hours, red day (Tempo) |
| `BBRHPJR` | Wh | Index, peak hours, red day (Tempo) |
| `PEJP` | min | Mobile peak notice (EJP), 30 min before |
| `IINST` | A | Instantaneous intensity (single phase) |
| `IINST1` | A | Instantaneous intensity, phase 1 |
| `IINST2` | A | Instantaneous intensity, phase 2 |
| `IINST3` | A | Instantaneous intensity, phase 3 |
| `IMAX` | A | Maximum intensity (single phase) |
| `IMAX1` | A | Maximum intensity, phase 1 |
| `IMAX2` | A | Maximum intensity, phase 2 |
| `IMAX3` | A | Maximum intensity, phase 3 |
| `ADPS` | A | Subscribed intensity exceeded warning |
| `ADIR1` | A | Intensity exceeded warning, phase 1 |
| `ADIR2` | A | Intensity exceeded warning, phase 2 |
| `ADIR3` | A | Intensity exceeded warning, phase 3 |
| `PMAX` | VA | Maximum apparent power (three-phase) |
| `PAPP` | VA | Instantaneous apparent power |

### Text sensors

#### Standard mode

| Tag name | Description |
|---|---|
| `ADSC` | Meter address (serial number) |
| `DATE` | Current date and time (season + SYYMMDDhhmmss) |
| `NGTF` | Supplier tariff name |
| `LTARF` | Current tariff label |
| `STGE` | Status register (hexadecimal) |
| `DPM1` | Mobile peak period 1 start |
| `DPM2` | Mobile peak period 2 start |
| `DPM3` | Mobile peak period 3 start |
| `FPM1` | Mobile peak period 1 end |
| `FPM2` | Mobile peak period 2 end |
| `FPM3` | Mobile peak period 3 end |
| `MSG1` | Short message |
| `MSG2` | Ultra-short message |
| `PRM` | Delivery point reference (PRM) |
| `PJOURF+1` | Next provider calendar day profile |
| `PPOINTE` | Peak day profile |

#### Historical mode

| Tag name | Description |
|---|---|
| `ADCO` | Meter address (serial number) |
| `OPTARIF` | Tariff option |
| `PTEC` | Current tariff period |
| `DEMAIN` | Tomorrow colour (Tempo) |
| `HHPHC` | Peak/off-peak schedule group |
| `MOTDETAT` | Meter status word |
| `PPOT` | Potential presence (three-phase) |

### Binary sensors, numbers, selects, switches

None.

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

### Link quality diagnostics

When `power_estimation:` is enabled the four diagnostic sensors above are published for every received frame.
They tell you quickly whether a flat estimator curve comes from the estimator or from the link: a `frame_period`
well above 1 s, or fast growing `crc_errors` / `lost_frames`, means the UART data does not reach the hub intact.
On a busy ESP32 enlarge the receive buffer (`rx_buffer_size: 2048` in the `uart:` block). Isolated lost frames are
bridged by the estimators; only a gap longer than 60 s restarts them.

### Fusion estimator (`active_power_fusion`)

A complementary filter. The mean level `Pe` comes from the edge estimator (slow, but it needs no assumption on
cos φ), the fast variations come from the apparent power:

`P = Pe + g × (S − S̄)`, with `S̄` the apparent power low-passed with `fusion_tau` and
`g = clamp(S̄ / Pe, 1, fusion_max_gain)` (the observed S/P ratio, bounded).

On a consumer Linky the apparent power drops to 0 when the installation injects and the consumption index stops.
Whenever `SINSTS` is 0 the sensor reports `−fusion_injection_power` (the magnitude of the injection is not
measurable), which gives a regulator the sign it needs to push back from the injection side. The filter restarts
when the apparent power comes back. Until the edge estimator has its first interval (about two Wh increments), the level is taken
from `active_power_cosphi`, so the sensor never keeps a stale value.

This relies on the meter reporting `SINSTS = 0` while injecting. It holds in the simulation; verify it on your
own Linky before relying on it.

## Limitations

* `active_power_cosphi` and `active_power_edge` are consumption only: when the meter injects, `SINSTS` is 0 and
  the index does not increase, so both give 0 W. Only `active_power_fusion` can be negative, and then only as a
  fixed value.
* Single power value: three-phase meters are handled through the total (`SINSTS`/`PAPP`), not per phase.
* The cos φ estimate needs some time to converge after boot (the first samples are discarded and the window
  starts at `default_cosphi`). Expect a few minutes with a loaded line.
* Frames with a missing apparent power or energy tag, or a gap of more than 10 s, restart the accumulation (logged as a warning, `Estimators restarted`). Set the logger to `VERBOSE` for one line per frame (S, index, frame period, index step).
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

Signed scenario (zero-injection: a load of about 300 W, a reactive part, and an inverter following it with a slow
random offset, so the net power crosses 0; the meter reports 0 VA while injecting). Mean absolute error against the
true net power, in W, and share of frames where the sign of `active_power_fusion` is right:

| Scenario | `active_power_cosphi` (W) | `active_power_edge` (W) | `active_power_fusion` (W) | Fusion sign correct (%) |
|---|---|---|---|---|
| Load noise 5 W | 74.5 | 87.8 | 34.9 | 99.6 |
| Load noise 40 W | 82.7 | 96.6 | 41.6 | 98.3 |
| Load noise 40 W + 1 kW hob cycling every 5 s | 280.8 | 508.6 | 385.7 | 99.0 |

With a fast, large load cycling (last row) the fusion is worse than the cos φ estimator: its gain is a bounded
guess of the S/P ratio. These are simulated loads with a constant cos φ per load; real appliances are noisier. The component was also
built for the ESPHome `host` platform and fed with synthetic standard-mode frames through a pseudo-terminal.

The component root also contains two complete configurations declaring every entity of each mode:
`test_teleinfo_standard.yaml` (standard) and `test_teleinfo_historical.yaml` (historical).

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
