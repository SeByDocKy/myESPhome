# multirs - Victron Multi RS Solar over VE.Can (experimental)

Native ESPHome component for a **Victron Multi RS Solar** on a VE.Can bus. It sits on the [`vecan`](../vecan/README.md)
hub (any ESPHome `canbus`, e.g. an MCP2515) and works with or without a Cerbo GX on the bus.

> **Status: experimental, not tested on real hardware.** It was written from the public "VE.Can registers" list and
> from community reports, and checked only against a scripted fake device on a host build. Which registers a Multi RS
> really answers, and their scales, are **assumptions**. The component therefore ships discovery helpers, and writes
> are off by default.

## Configuration

```yaml
multirs:
  id: rs1
  vecan_id: vecan_hub
  address: 0x40              # logged by the vecan hub: "Victron device found at address 0x.."
  poll_interval: 10s         # register polling (battery values are broadcast, not polled)
  battery_instance: 0        # NMEA 2000 battery instance in PGN 127508
  write_enabled: false       # default: nothing is ever written
  log_unknown_registers: false
  scan_pages: []             # e.g. [0x2200, 0xD000]
```

## Entities

35 entities: 20 sensors, 5 text sensors, 5 binary sensors, 1 number, 1 select, 3 switches. The writable ones need `write_enabled: true`.
The scales of the register based sensors are assumptions (see below): correct them with a `multiply:` filter.

| Platform | Key | Source | Unit / values | Writable |
|----------|-----|--------|---------------|----------|
| sensor | `battery_voltage` | PGN 127508 | V | no |
| sensor | `battery_current` | PGN 127508 | A | no |
| sensor | `battery_power` | computed (V × I) | W | no |
| sensor | `battery_temperature` | PGN 127508 | °C | no |
| sensor | `ac_in_voltage` | VREG `0x2230` (sn16, 0.01) | V | no |
| sensor | `ac_in_current` | VREG `0x2231` (sn16, 0.1) | A | no |
| sensor | `ac_in_power` | VREG `0x2234` (sn32, 1) | W | no |
| sensor | `ac_in_apparent_power` | VREG `0x2235` (sn32, 1) | VA | no |
| sensor | `ac_in_frequency` | VREG `0x2238` (un16, 0.01) | Hz | no |
| sensor | `ac_out_voltage` | VREG `0x2200` (sn16, 0.01) | V | no |
| sensor | `ac_out_current` | VREG `0x2201` (sn16, 0.1) | A | no |
| sensor | `ac_out_power` | VREG `0x2204` (sn32, 1) | W | no |
| sensor | `ac_out_apparent_power` | VREG `0x2205` (sn32, 1) | VA | no |
| sensor | `ac_out_frequency` | VREG `0x2208` (un16, 0.01) | Hz | no |
| sensor | `pv_voltage` | VREG `0xEDBB` (un16, 0.01) | V | no |
| sensor | `pv_power` | VREG `0xEDBC` (un32, 0.01) | W | no |
| sensor | `energy_today` | VREG `0xEDD3` (un32, 0.01) | kWh | no |
| sensor | `energy_yesterday` | VREG `0xEDD1` (un32, 0.01) | kWh | no |
| sensor | `energy_total` | VREG `0xEDDD` (un32, 0.01) | kWh | no |
| sensor | `internal_temperature` | VREG `0xEDDB` (sn16, 0.01) | °C | no |
| text_sensor | `state` | VREG `0x0201` | generic Victron device state | no |
| text_sensor | `error` | VREG `0xEDDA` | charger error table (inverter specific codes: Unknown) | no |
| text_sensor | `firmware_version` | VREG `0x0102` | read once | no |
| text_sensor | `model` | VREG `0x010B` | read once | no |
| text_sensor | `serial_number` | VREG `0x010A` | read once | no |
| binary_sensor | `charging` | VREG `0x0201` in bulk / absorption / float / storage / equalize / ... | on / off | no |
| binary_sensor | `inverting` | VREG `0x0201` = inverting | on / off | no |
| binary_sensor | `fault` | VREG `0x0201` = fault | on / off | no |
| binary_sensor | `ac_in_connected` | VREG `0x0204` (active input, 0xF0 = not connected) | on / off | no |
| binary_sensor | `remote_control` | VREG `0x0202` bit 0 | on / off | no |
| number | `ac_in_current_limit` | VREG `0x0214` write, `0x0210` shown (un16, 0.1 A) | A | **yes** |
| select | `mode` | VREG `0x0200` (un8) | Charger only (1), Inverter only (2), On (3), Off (4), Eco (5) | **yes** |
| switch | `ups_function` | VREG `0xD067` bits 0-1 | on / off | **yes** |
| switch | `generator_load_moderation` | VREG `0xD067` bits 2-3 | on / off | **yes** |
| switch | `weak_ac_input` | VREG `0xD067` bits 4-5 | on / off | **yes** |

Where the registers and scales come from: `0x0200`, `0x0201`, `0x0202`, `0x0210`-`0x0214` are defined in Victron's public
*VE.Can registers* document (v23). `0x2200` (sn16, 0.01 V), `0x2201` (sn16, 0.1 A) and `0x2205` (sn32, 1 VA) are defined in
Victron's *VE.Direct HEX protocol, Phoenix Inverter* document; a Multi RS very probably shares these definitions, but this
is not confirmed. `0x2204`, `0x2208` and the AC input registers `0x2230`-`0x2238` come from community discovery: their
presence and scale are pure assumptions. Venus OS's VE.Can driver (`dbus-vecan`) is not open source, so there is no
reference implementation to check against.

A register the device refuses (NACK) is no longer polled and its entity stays "unknown".

`state` and `error` use the generic Victron state / charger-error tables; error numbers specific to the inverter
are shown as "Unknown".

## Verifying your unit

1. Keep `listen_only: true` first: the battery sensors and the device address appear without transmitting.
2. Switch to normal mode and compare each sensor with VictronConnect or the Cerbo.
3. If a value is wrong, fix it in YAML, no recompile of the component needed:
   ```yaml
   ac_out_power:
     name: ${name}_ac_out_power
     filters:
       - multiply: 0.1
   ```
4. To discover what your unit answers, set `scan_pages: [0x2200, 0xD000]` (or other pages) and
   `log_unknown_registers: true`. Each page is requested three times with the VREG "whole page" mask (0xFF00) and every
   register received is logged at INFO level as `SCAN register 0x.... (n bytes): hex`. Whether a Multi RS answers
   page requests is not verified either.

## Writing (off by default)

Settings live in the device's non-volatile memory, so this is meant for occasional changes, not control loops.
With `write_enabled: true`:

- the three **switches** change one 2-bit field of register **0xD067** ("AC input 1 control behaviour": 1 = yes,
  2 = no). The other fields are kept as the device reports them (read-modify-write), so the switch is refused until
  the register has been read once. Community reports say the Victron `vreg` tool refuses this register and a raw CAN
  frame is accepted; this component sends a raw VREG write, which is **unverified** on a real unit.
- the **number** `ac_in_current_limit` sets the AC input 1 current limit (shore / generator limit), following the
  "Dynamic Charger Control" procedure of the v23 document:
  1. it reads the device's range (`0x0211` min, `0x0212` max) and the "remote control used" mask (`0x0202`), and
     refuses to write until it knows them;
  2. a value outside the device's min..max range is refused locally, and **0 is never sent** (it means "minimum
     current / bypass");
  3. if bit 0 of `0x0202` is not set, the component first writes it (we take control of the AC IN1 limit), waits for
     the confirmation, then writes the limit to `0x0214` (un16, units of 0.1 A);
  4. the entity shows the active limit `0x0210` and changes only when the device confirms; the device's `0xC001` NACK
     (another panel controls the limit, e.g. a Digital Multi Control) is logged;
  5. since the interface may forget the handshake (volatile), the component writes bit 0 again when it sees it cleared.
  `min_value` and `max_value` are mandatory in YAML: set them to the rating of your breaker or generator.
- the **select** writes register 0x0200. The values 1 = Charger only, 2 = Inverter only, 3 = On, 4 = Off, 5 = Eco are
  an assumption. Choosing "Off" really switches the device off.
- a value equal to the one the device already has is not written; two writes of one register are at least 10 s apart;
  the device must confirm by broadcasting the new value, otherwise the register is read back and the entity returns
  to the real value (an error is logged). A refusal (NACK) is logged with its meaning.
- not written with `listen_only: true`.

## Not covered

- Number entities for the charge limits (scales unknown).
- The ESS power limits `0xD09F` (feed-in) and `0xD0A0` (consume), sn32 in 1 W, `0x7FFFFFFF` = no limit, with a 60 s
  timeout (reported in Victron's `venus` issue tracker, #1651): they must be refreshed periodically, which does not fit
  the "occasional write" model of this component.
- AC input 2 (`0x0220`-`0x0224`).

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
