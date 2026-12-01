# smartsolar

Native ESPHome component for **Victron MPPT solar chargers with a VE.Can port** (BlueSolar / SmartSolar MPPT 150/xx),
built on the [`vecan`](../vecan/README.md) hub. Reads the live values and the main settings, and can change the
charger settings (`number` / `switch`, see [Writing settings](#writing-settings)).

Live values are broadcast by the charger as standard NMEA 2000 PGNs and are simply listened to. Everything else is
read from Victron registers (VREGs) requested every `poll_interval`.

## Configuration

```yaml
vecan:
  id: vecan_hub
  canbus_id: can_bus

smartsolar:
  id: mppt1
  vecan_id: vecan_hub
  address: 0x20          # source address of the charger on the bus
  poll_interval: 10s     # register polling period (default 10s)
  battery_instance: 0    # NMEA 2000 battery instance carrying the battery side in PGN 127508
  pv_instance: 1         # ... and the PV side

sensor:
  - platform: smartsolar
    smartsolar_id: mppt1
    battery_voltage: { name: "Battery Voltage" }
    pv_power:        { name: "PV Power" }
    # see the table below for all keys

text_sensor:
  - platform: smartsolar
    smartsolar_id: mppt1
    state: { name: "Charger State" }

binary_sensor:
  - platform: smartsolar
    smartsolar_id: mppt1
    solar_activity: { name: "Daylight" }

select:
  - platform: smartsolar
    smartsolar_id: mppt1
    battery_type:
      name: "Battery Type"
      types:                 # option name: value of register 0xEDF1 (see below)
        "User defined": 255
        "AGM": 4

number:
  - platform: smartsolar
    smartsolar_id: mppt1
    absorption_voltage:
      name: "Absorption Voltage"
      min_value: 52.0      # mandatory: the limits of YOUR battery
      max_value: 58.4

switch:
  - platform: smartsolar
    smartsolar_id: mppt1
    charger: { name: "Charger" }
```

`example_smartsolar.yaml` (repository root) is a complete ESP32 + MCP2515 example. Several chargers can share one bus:
add one `smartsolar:` block per charger, each with its own `address`.

### Finding the address

Flash the example in `listen_only` mode: the hub logs `Victron device found at address 0x..` for every Victron node.
If nothing is received for 30 s the component warns; check the bit rate (250 kbit/s), the MCP2515 crystal (`clock`),
the wiring and the bus termination (120 Ω at both ends).

## Entities

41 entities: 23 sensors, 7 text sensors, 5 binary sensors, 4 numbers, 1 select, 1 switch.

| Platform | Key | Source | Unit / values | Writable |
|----------|-----|--------|---------------|----------|
| sensor | `battery_voltage` | PGN 127508, `battery_instance` | V | no |
| sensor | `battery_current` | PGN 127508, `battery_instance` | A | no |
| sensor | `battery_power` | computed (V × I) | W | no |
| sensor | `battery_temperature` | PGN 127508, `battery_instance` | °C | no |
| sensor | `pv_voltage` | PGN 127508, `pv_instance` | V | no |
| sensor | `pv_current` | PGN 127508, `pv_instance` | A | no |
| sensor | `pv_power` | computed (V × I) | W | no |
| sensor | `energy_today` | VREG `0xEDD3` | kWh | no |
| sensor | `energy_yesterday` | VREG `0xEDD1` | kWh | no |
| sensor | `energy_total` | VREG `0xEDDD` | kWh | no |
| sensor | `max_power_today` | VREG `0xEDD2` | W | no |
| sensor | `max_power_yesterday` | VREG `0xEDD0` | W | no |
| sensor | `internal_temperature` | VREG `0xEDDB` | °C | no |
| sensor | `absorption_voltage` | VREG `0xEDF7` | V | no (see `number`) |
| sensor | `float_voltage` | VREG `0xEDF6` | V | no (see `number`) |
| sensor | `max_charge_current` | VREG `0xEDF0` | A | no (see `number`) |
| sensor | `input_voltage` | VREG `0xEDBB` (PV side seen by the charger) | V | no |
| sensor | `input_power` | VREG `0xEDBC` | W | no |
| sensor | `output_voltage` | VREG `0xEDD5` (battery side) | V | no |
| sensor | `output_current` | VREG `0xEDD7` | A | no |
| sensor | `output_power` | VREG `0xEDD6` | W | no |
| sensor | `charger_max_current` | VREG `0xEDDF` (charger rating) | A | no |
| sensor | `battery_temperature_reg` | VREG `0xEDEC` (K converted to °C) | °C | no |
| text_sensor | `state` | VREG `0x0201` | Off, Bulk, Absorption, Float, ... (v23 table) | no |
| text_sensor | `error` | VREG `0xEDDA` | charger error as text (v23 table) | no |
| text_sensor | `firmware_version` | VREG `0x0102` | e.g. `1.23`, read once | no |
| text_sensor | `model` | VREG `0x010B` | product name, read once | no |
| text_sensor | `serial_number` | VREG `0x010A` | read once | no |
| text_sensor | `tracker_mode` | VREG `0xEDB3` | Off, Limited, MPP tracking | no |
| text_sensor | `additional_state` | VREG `0xEDD4` | active items, e.g. Temperature dimming, or None | no |
| binary_sensor | `relay` | PGN 127501, status 1 | on / off | no |
| binary_sensor | `alarm` | PGN 127501, status 2 | on / off | no |
| binary_sensor | `low_voltage` | PGN 127501, status 3 | on / off | no |
| binary_sensor | `high_voltage` | PGN 127501, status 4 | on / off | no |
| binary_sensor | `solar_activity` | PGN 127501, status 5 | on / off | no |
| number | `absorption_voltage` | VREG `0xEDF7` (un16, 0.01 V) | V | **yes** |
| number | `float_voltage` | VREG `0xEDF6` (un16, 0.01 V) | V | **yes** |
| number | `equalization_voltage` | VREG `0xEDF4` (un16, 0.01 V) | V | **yes** |
| number | `max_charge_current` | VREG `0xEDF0` (un16, 0.1 A) | A | **yes** |
| select | `battery_type` | VREG `0xEDF1` (un8) | the entries of `types` (255 = user defined) | **yes** |
| switch | `charger` | VREG `0x0200` device mode | on / off | **yes** |

`input_*` and `output_*` come from registers that Victron defines for the HEX protocol; the docs say the charger
normally broadcasts the live data as PGNs, so these registers may be absent on some models (they are then NACKed once and
no longer polled). They are an alternative to the PGN based `pv_*` / `battery_*` entities, handy when the instance
numbers of the PGNs are not what you expect.

Only the registers behind the entities you configure are requested. A register the charger refuses with a NACK is
logged once and not polled again; a value reported as "not available" is published as `NaN`.

## Writing settings

| Platform | Key | VREG | Range enforced by the component |
|----------|-----|------|---------------------------------|
| number | `absorption_voltage` | `0xEDF7` (un16, 0.01 V) | `min_value`..`max_value` from YAML, and 5..70 V |
| number | `float_voltage` | `0xEDF6` (un16, 0.01 V) | same; must not exceed the absorption voltage |
| number | `equalization_voltage` | `0xEDF4` (un16, 0.01 V) | same |
| number | `max_charge_current` | `0xEDF0` (un16, 0.1 A) | `min_value`..`max_value` from YAML, and 0..100 A |
| switch | `charger` | `0x0200` device mode (un8) | off = 4; on = the last non-off mode the charger reported (1 by default) |
| select | `battery_type` | `0xEDF1` (un8) | only the values listed in `types` (default: `"User defined": 255`) |

`battery_type`: Victron's register document only defines 255 = user defined; the predefined types are charger specific
("refer to the charger manual"), so you list the ones of your charger yourself in `types`
(`name: register value`). A value reported by the charger that is not in `types` is logged and leaves the entity
unknown. Changing the type makes the charger load other charge settings: right after the confirmation the component
reads absorption / float / equalisation / maximum current again. Changing it away from 255 locks the settings of
the numbers above (the charger refuses their writes).

These registers live in the **non-volatile memory** of the charger and are meant for occasional configuration, not
for continuous regulation. A wrong battery voltage can damage a battery. The component therefore applies these rules:

- `min_value` and `max_value` are **mandatory** on every `number`: write down the limits of your battery.
- Writing needs a transmitting hub: it is refused when `vecan` is in `listen_only`, and while the address claim runs.
- A value equal to the one the charger already reports is never written.
- Writes are **debounced** (1.5 s for numbers: dragging a slider results in one write) and a register is not written
  more than once every **10 s**; later requests are merged into one write.
- `float_voltage` > `absorption_voltage` is refused locally (both when known from the charger or from a pending write).
- The entity is **only updated once the charger confirms** (it broadcasts the register with its new value).
  If nothing arrives within 2 s the register is read back; if the charger still has another value, an error is logged
  and the entity goes back to the real value. A NACK (for example `0x8300` value out of range) does the same.
- Do not drive these entities from a fast automation loop.
- Per Victron's register document (v23): the charge-algorithm settings (absorption, float, equalisation voltage...) can
  only be changed when the **battery type is "user defined" (255)**, otherwise the charger refuses the write (NACK).
  Some chargers also ignore them when a physical switch or a BMS controls the charging.

Frame layout (from Victron's register document): `66 99 regL regH v0 v1 v2 v3`, sent to the charger's address.
Example, absorption 58.00 V: `66 99 F7 ED A8 16 00 00`.

Not implemented: battery type, automatic equalisation, load output control and other settings, whose value tables
differ between models. They need to be checked on a real charger first (a register the charger does not have is
answered with a NACK).

## Verification status

- Unit tests (`tests/test_vecan_proto.cpp`) replay the frames given as examples in Victron's register document.
- `tests/host_e2e.yaml` runs the whole stack natively against a scripted fake MPPT: address claim, discovery, broadcast
  decoding, register requests, fast-packet model name, NACK handling, frames of other devices being ignored.
- The same run replays a write scenario (`tests/host_e2e.yaml`, `interval:` script): confirmed write, local refusals
  (float above absorption, outside the hard limits), charger NACK, write not applied by the charger, on/off switch
  with the 10 s spacing, and three quick slider changes merged into one write.
- **Not yet tested on a real charger.** The write format and the register ids come from Victron's public register
  document (v23, 2026-09); the mode values are `4` = off and, for "on", whatever non-off mode the charger reports
  (the register document lists 1 = charger only, 3 = on, 5 = eco for VE.Bus products, MPPTs usually use 1); confirm
  on your charger: use `listen_only: false`, read `0x0200` first (the `charger` switch reflects it) and then try. The PGN/register meanings come from Victron's public documents, which describe
  the BlueSolar MPPT 150/70 and 150/85 (PV on battery instance 1 of PGN 127508, binary status bits 1..5).
  Newer SmartSolar VE.Can models may map things differently: if `pv_*` stay empty, sniff the bus in `listen_only` mode
  and adjust `battery_instance` / `pv_instance`.

## License

MIT License

Copyright (c) e-2-nomy

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
