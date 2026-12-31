# `bno055` — Bosch BNO055 9-DOF absolute orientation sensor (native ESPHome component)

Native ESPHome integration for the **Bosch BNO055** (accelerometer + gyroscope +
magnetometer with an on-chip sensor-fusion microcontroller) over I²C. It is
a hub component (`BNO055Component`, a `PollingComponent` + `i2c::I2CDevice`) plus
four sub-platforms (`sensor`, `text_sensor`, `button`, `select`), all parented to the hub via
`Parented<BNO055Component>` — the same pattern used in [`ez1m`](../ez1m) and
[`pcm3k6w`](../pcm3k6w).

The hub talks to the chip registers directly through ESPHome's I²C API (no dependency on the ESP-IDF
`bno055` managed component). On every `update_interval` it reads the whole data set and dispatches
the decoded values to whichever entities were declared in YAML. No entity is
created unless you explicitly list it.

Features:

- Sensor fusion output: Euler angles, unit quaternion, linear acceleration, gravity vector.
- Raw calibrated accelerometer / gyroscope / magnetometer vectors, chip temperature.
- Per-sensor calibration status (0–3) and chip system status / error text.
- **Calibration persistence**: offsets are saved to flash once the chip is fully calibrated and restored at boot.
- **Calibration buttons**: save the current offsets on demand, or reset the calibration to start over.
- **Axis remapping** for sensors that are not mounted in the standard orientation, either fixed in YAML or
  chosen at runtime with the `mounting_orientation` select (placements P0–P7 of the datasheet).

## Installation

```yaml
external_components:
  - source: "github://SeByDocKy/myESPhome@main"
    components: [bno055]
    refresh: 10s
```

## Wiring

| BNO055 | ESP32 |
|--------|-------|
| `VIN`  | 3.3 V |
| `GND`  | GND   |
| `SDA`  | I²C SDA (e.g. `GPIO16`) |
| `SCL`  | I²C SCL (e.g. `GPIO17`) |
| `ADR`  | GND → address `0x28`, VCC → address `0x29`; left unconnected → `0x29` on the tested module |

```yaml
i2c:
  sda: GPIO16
  scl: GPIO17
  frequency: 400kHz
```

> On an ESP32-S3, avoid `GPIO19` / `GPIO20`: they are the USB D− / D+ pins and can hold the I²C bus low.

## Hub configuration (`bno055:`)

```yaml
bno055:
  id: imu
  address: 0x29                # ADR left unconnected on the tested module; 0x28 if ADR is tied to GND
  operation_mode: NDOF
  use_external_crystal: true
  save_calibration: true
  restore_calibration: true
  update_interval: 1s
```

| Option                 | Type    | Default | Required | Description |
|------------------------|---------|---------|----------|-------------|
| `id`                   | ID      | auto    | No       | ID of the hub, referenced by every sub-platform as `bno055_id`. |
| `i2c_id`               | ID      | —       | No (inherited from `i2c.i2c_device_schema`) | The `i2c:` bus the BNO055 is wired to. |
| `address`              | int     | `0x28`  | No       | I²C address: `0x28` (ADR low) or `0x29` (ADR high). With the `ADR` pin left unconnected, the module used for testing answers at `0x29`; on other boards a pull-down may give `0x28`, so scan the bus if unsure. |
| `update_interval`      | time    | `60s`   | No       | How often the registers are read and published (standard `PollingComponent` option). Set it much lower for an IMU (`1s`, `200ms`, …). |
| `operation_mode`       | enum    | `NDOF`  | No       | Fusion mode, see the table below. |
| `use_external_crystal` | boolean | `true`  | No       | Use the external 32.768 kHz crystal (recommended by Bosch for accuracy). Set to `false` if your module has none. |
| `save_calibration`     | boolean | `true`  | No       | Save the calibration offsets to flash when the chip reports 3/3/3/3. See [Calibration persistence](#calibration-persistence). |
| `restore_calibration`  | boolean | `true`  | No       | Write the saved offsets back to the chip at boot. |
| `axis_remap`           | block   | —       | No       | Axis remapping, see [Axis remapping](#axis-remapping). |

`operation_mode` values:

| Value          | Sensors fused               | Notes |
|----------------|-----------------------------|-------|
| `NDOF`         | accelerometer + gyroscope + magnetometer | Full 9-DOF absolute orientation (default). |
| `NDOF_FMC_OFF` | same as `NDOF`              | Same fusion as `NDOF` with the chip's fast magnetometer calibration turned off. |
| `IMU`          | accelerometer + gyroscope   | Relative orientation, no magnetometer: fast and immune to magnetic disturbances, heading is relative. |
| `COMPASS`      | accelerometer + magnetometer | Absolute heading, for slowly moving applications. |
| `M4G`          | accelerometer + magnetometer | Relative heading, magnetometer used as a gyroscope replacement. |

`MULTI_CONF` is enabled: several BNO055 (e.g. at `0x28` and `0x29`) can be declared with different `id`s. Each one keeps its own calibration slot in flash (keyed by I²C address).

## `sensor:` platform

```yaml
sensor:
  - platform: bno055
    bno055_id: imu
    heading:
      name: ${name}_heading
    gravity_z:
      name: ${name}_gravity_z
```

All keys are optional — declare only the ones you want. Each accepts the standard
ESPHome `sensor:` options (`name`, `id`, `filters`, `web_server`, `entity_category`, …) on top of the
pre-set `unit_of_measurement`, `device_class`, `state_class` and `accuracy_decimals` shown below.

Icons: `mdi:axis-<x|y|z>-arrow` for linear vectors, `mdi:axis-<x|y|z>-rotate-clockwise` for
angular rates, `mdi:compass` for heading, `mdi:magnet` for the magnetic field,
`mdi:thermometer` for temperature (same convention as [`ez1m`](../ez1m)).

| Key | Unit | Device class | State class | Accuracy | Icon | Notes |
|-----|------|--------------|-------------|----------|------|-------|
| `heading` | ° | — | measurement | 2 | `mdi:compass` | Euler angle around Z, 0–360°. |
| `roll` | ° | — | measurement | 2 | `mdi:rotate-3d` | Euler roll angle. |
| `pitch` | ° | — | measurement | 2 | `mdi:angle-acute` | Euler pitch angle. |
| `quaternion_w`, `quaternion_x`, `quaternion_y`, `quaternion_z` | — | — | measurement | 4 | `mdi:orbit-variant` | Unit quaternion (1 LSB = 2⁻¹⁴). |
| `linear_acceleration_x`, `_y`, `_z` | m/s² | — | measurement | 3 | `mdi:axis-x-arrow` … | Acceleration with gravity removed (fusion modes only). |
| `gravity_x`, `_y`, `_z` | m/s² | — | measurement | 3 | `mdi:axis-x-arrow` … | Gravity vector (fusion modes only). |
| `acceleration_x`, `_y`, `_z` | m/s² | — | measurement | 3 | `mdi:axis-x-arrow` … | Calibrated accelerometer, gravity included. |
| `gyroscope_x`, `_y`, `_z` | °/s | — | measurement | 2 | `mdi:axis-x-rotate-clockwise` … | Calibrated angular rate. |
| `magnetic_field_x`, `_y`, `_z` | µT | — | measurement | 2 | `mdi:magnet` | Calibrated magnetic field. |
| `temperature` | °C | temperature | measurement | 0 | `mdi:thermometer` | Chip temperature (1 °C resolution). |
| `calibration_system` | — | — | measurement | 0 | `mdi:check-decagram-outline` | System calibration level, 0 (uncalibrated) – 3 (fully calibrated). `entity_category: diagnostic`. |
| `calibration_gyroscope` | — | — | measurement | 0 | `mdi:check-decagram-outline` | Gyroscope calibration level, 0–3. `entity_category: diagnostic`. |
| `calibration_accelerometer` | — | — | measurement | 0 | `mdi:check-decagram-outline` | Accelerometer calibration level, 0–3. `entity_category: diagnostic`. |
| `calibration_magnetometer` | — | — | measurement | 0 | `mdi:check-decagram-outline` | Magnetometer calibration level, 0–3. `entity_category: diagnostic`. |

The units are fixed (`UNIT_SEL = 0x00`: m/s², °/s, degrees, °C, Windows orientation convention).

## `text_sensor:` platform

```yaml
text_sensor:
  - platform: bno055
    bno055_id: imu
    system_status:
      name: ${name}_system_status
    system_error:
      name: ${name}_system_error
```

| Key             | Icon | Notes |
|-----------------|------|-------|
| `system_status` | `mdi:state-machine` | One of `Idle`, `System error`, `Initializing peripherals`, `System initialization`, `Executing self-test`, `Sensor fusion running`, `Running without fusion`, or `Unknown`. `entity_category: diagnostic`. |
| `system_error`  | `mdi:alert-circle-outline` | Decoded `SYS_ERR` register: `No error`, `Peripheral initialization error`, `System initialization error`, `Self-test failed`, `Register map write error`, `Fusion algorithm configuration error`, … `entity_category: diagnostic`. |

A warning is also logged on every update while `SYS_STATUS` reports a system error.

## `button:` platform

```yaml
button:
  - platform: bno055
    bno055_id: imu
    save_calibration_now:
      name: ${name}_save_calibration_now
    reset_calibration:
      name: ${name}_reset_calibration
```

| Key | Icon | Entity category | Action |
|-----|------|-----------------|--------|
| `save_calibration_now` | `mdi:content-save` | config | Reads the chip's current offsets and stores them in flash immediately, even if the levels are below 3/3/3/3. |
| `reset_calibration` | `mdi:restart` | config | Zeroes the chip's offset registers (factory state) and overwrites the stored offsets with zeros, so the sensor recalibrates from scratch and nothing stale is restored at the next boot. |

Both buttons briefly switch the chip to CONFIG mode and back (about 26 ms without data). After a
reset, the automatic save stays blocked until the calibration levels have dropped below 3/3/3/3 and
reached it again, so zeros are never saved as a "calibrated" state. If the levels never drop, press
`save_calibration_now` once the board is calibrated.

## `select:` platform

```yaml
select:
  - platform: bno055
    bno055_id: imu
    mounting_orientation:
      name: ${name}_mounting_orientation
```

| Key | Icon | Entity category | Default | Action |
|-----|------|-----------------|---------|--------|
| `mounting_orientation` | `mdi:axis-arrow` | config | `P1` | Chooses one of the 8 mounting placements P0–P7 of the datasheet (§3.4, tables 3-4/3-5). The choice is written to `AXIS_MAP_CONFIG` / `AXIS_MAP_SIGN`, stored in flash and restored at boot. |

Every option shows the output axes (X, Y, Z, each one a signed axis of the chip) and a short English description:

| Option | AXIS_MAP_CONFIG | AXIS_MAP_SIGN |
|--------|-----------------|---------------|
| `P0: X=-Y, Y=+X, Z=+Z (face up, rotated 90 deg CCW from P1)` | `0x21` | `0x04` |
| `P1: X=+X, Y=+Y, Z=+Z (face up, datasheet default)` | `0x24` | `0x00` |
| `P2: X=-X, Y=-Y, Z=+Z (face up, rotated 180 deg)` | `0x24` | `0x06` |
| `P3: X=+Y, Y=-X, Z=+Z (face up, rotated 90 deg CW from P1)` | `0x21` | `0x02` |
| `P4: X=+X, Y=-Y, Z=-Z (face down, flipped about X)` | `0x24` | `0x03` |
| `P5: X=+Y, Y=+X, Z=-Z (face down, rotated 90 deg CCW from P4)` | `0x21` | `0x01` |
| `P6: X=-Y, Y=-X, Z=-Z (face down, rotated 180 deg from P4)` | `0x21` | `0x07` |
| `P7: X=-X, Y=+Y, Z=-Z (face down, rotated 90 deg CW from P4)` | `0x24` | `0x05` |

Changing the option briefly switches the chip to CONFIG mode and back (about 26 ms without data); the fusion
restarts, the calibration offsets are kept. When this select is configured, it owns the mounting orientation and
the hub's `axis_remap` block is ignored (a warning is logged).

> **Datasheet erratum:** Bosch's support forum reports that the `AXIS_MAP_SIGN` values of P4 and P7 are swapped in
> the datasheet (page 27). This component uses the values printed in the datasheet and in Adafruit's driver, which
> match the axes shown in the option labels. If you mount the sensor face down and the axes look wrong, check the
> sign of the gravity on Z / X in the sensors and pick the option whose labelled axes match what you see.

## Calibration persistence

The BNO055 calibrates itself continuously but starts from scratch after every power-up
(the magnetometer in particular). With the default settings the hub keeps the calibration
across reboots:

- **Save** (`save_calibration: true`): as soon as the chip reports full calibration
  (`calibration_system = calibration_gyroscope = calibration_accelerometer = calibration_magnetometer = 3`),
  the 22 offset/radius registers (`0x55`–`0x6A`) are read and written to flash with the ESPHome
  preferences API (one slot per I²C address). Reading them requires a short excursion to CONFIG mode
  (about 26 ms without data), which only happens at the moment full calibration is first reached.
  The save is re-armed when calibration drops below 3/3/3/3, so a later full re-calibration
  (e.g. after the magnetometer drifted) is saved again.
- **Restore** (`restore_calibration: true`): at `setup()`, if saved offsets exist, they are written
  back to the chip while it is still in CONFIG mode, before switching to the fusion mode. The chip
  keeps calibrating on top of them, so they are a starting point, not a frozen value.

### How to calibrate

![BNO055 calibration movements](docs/calibration.gif)

*Illustration of the three movements. The real levels are published by the `calibration_*` sensors.*

The chip calibrates itself in the background while it runs in a fusion mode (`NDOF`, `IMU`, …), so
there is nothing to trigger: declare the four `calibration_*` sensors (see
[`test_bno055_default.yaml`](test_bno055_default.yaml)), watch them, and move the board as below.
Each level goes from `0` (uncalibrated) to `3` (fully calibrated).

| Step | Sensor | What to do | Tips |
|------|--------|------------|------|
| 1 | Gyroscope (`calibration_gyroscope`) | Put the board down and leave it **completely still** for a few seconds. | Usually the first to reach 3. It drops back to 0 after a reboot and recovers as soon as the board rests again. |
| 2 | Accelerometer (`calibration_accelerometer`) | Hold the board still in **6 stable positions**, one for each axis pointing up and down (±X, ±Y, ±Z), for about 2 s each, moving slowly between them. | Move slowly between positions, without shaking the board. |
| 3 | Magnetometer (`calibration_magnetometer`) | Draw a slow **figure-eight in the air**, rotating the board around all its axes. | Do it away from motors, magnets, steel tables, speakers and switching power supplies . It is often the slowest one to reach 3. |
| 4 | System (`calibration_system`) | Nothing to do. | It follows once the three sensors above are at 3. |

Until the magnetometer is calibrated, `heading` is not reliable in `NDOF` mode (it will jump when the
magnetometer level rises). `roll`, `pitch`, `gravity_*` and `linear_acceleration_*` only need the
accelerometer and gyroscope.

### Checking that the calibration is saved and restored

1. Calibrate until all four levels are `3`. The hub logs
   `Fully calibrated - saved calibration offsets to flash` once (log level `INFO`).
2. Reboot the ESP (power-cycle or reset button).
3. Right after boot, `calibration_accelerometer` and `calibration_magnetometer` should start above 0
   instead of from scratch. The gyroscope level depends on whether the board is at rest.
4. To see the boot message `Restored saved calibration offsets from flash`, read the logs through the
   serial port (`esphome logs <file>.yaml --device COM3`): it is printed during `setup()`, before the
   API connection is established, so `esphome logs` over Wi-Fi misses it.

The chip keeps calibrating on top of the restored offsets, so the levels are a starting point and
may not read `3/3/3/3` immediately. If the calibration later drops below `3/3/3/3` (typically the
magnetometer next to a magnet) and then reaches it again, the offsets are saved again.

## Axis remapping

If the sensor is not mounted with the standard axes, remap them:

```yaml
bno055:
  id: imu
  axis_remap:
    x_axis: Y
    y_axis: X
    z_axis: Z
    x_sign: POSITIVE
    y_sign: POSITIVE
    z_sign: NEGATIVE
```

| Option | Type | Default | Description |
|--------|------|---------|-------------|
| `x_axis`, `y_axis`, `z_axis` | `X` / `Y` / `Z` | `X` / `Y` / `Z` | Which physical axis of the chip feeds each output axis. The three values must be a permutation of `X`, `Y`, `Z` (validated at config time). |
| `x_sign`, `y_sign`, `z_sign` | `POSITIVE` / `NEGATIVE` | `POSITIVE` | Sign of each output axis. |

The mapping can also be chosen at runtime with the [`mounting_orientation` select](#select-platform), which takes
precedence over this block.

`AXIS_MAP_CONFIG` (`0x41`) and `AXIS_MAP_SIGN` (`0x42`) are only written when the `axis_remap`
block or the select is present; otherwise the chip's default identity mapping stays in effect. Bit layout:
`AXIS_MAP_CONFIG` = x in bits 1:0, y in bits 3:2, z in bits 5:4; `AXIS_MAP_SIGN` = x in bit 2, y in bit 1, z in bit 0.

## Optional platforms

None of `sensor:`, `text_sensor:`, `button:` and `select:` is required — declare only the platforms you need. The
hub's code that references each platform's concrete type is wrapped in `#ifdef USE_SENSOR` /
`#ifdef USE_TEXT_SENSOR` / `#ifdef USE_SELECT` guards, so a config that only uses `sensor:` compiles fine without
pulling in the `text_sensor` headers (and vice versa). The `button:` platform only calls two public
hub methods and needs no guard in the hub.

## Directory layout

```
bno055/
├── __init__.py                  # hub config schema + codegen (mode, crystal, calibration, axis remap)
├── bno055.h / bno055.cpp        # hub: I²C register access, fusion data decoding, calibration persistence
├── sensor/
│   ├── __init__.py              # 27 optional sensors
│   └── bno055_sensor.h          # BNO055Sensor (Parented<BNO055Component>)
├── text_sensor/
│   ├── __init__.py              # system_status, system_error
│   └── bno055_text_sensor.h     # BNO055TextSensor (Parented<BNO055Component>)
├── button/
│   ├── __init__.py              # save_calibration_now, reset_calibration
│   └── bno055_button.h          # two buttons forwarding to the hub (Parented<BNO055Component>)
├── select/
│   ├── __init__.py              # mounting_orientation (placements P0-P7)
│   └── bno055_select.h          # BNO055MountingSelect (Parented<BNO055Component>)
├── docs/
│   └── calibration.gif          # animated calibration procedure (used by this README)
├── test_bno055_default.yaml     # all entities, NDOF mode
├── test_bno055_remap.yaml       # IMU mode + axis remap, minimal entities
└── README.md
```

## Limitations

- Units are fixed (m/s², °/s, degrees, °C); radians and the Android orientation convention are not exposed.
- The preferences API cannot erase an entry, so `reset_calibration` stores zeros, which are ignored at boot.
- Only the fusion modes are exposed in `operation_mode` (no accelerometer-only, gyroscope-only, … modes).

## License

MIT License

Copyright (c) 2026 e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
