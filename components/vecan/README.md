# VE.Can for ESPHome

100% native ESPHome components for **Victron devices on a VE.Can bus** (NMEA 2000 flavour, CAN 2.0B, 250 kbit/s,
29-bit identifiers), without any Cerbo GX in the middle. They run on top of any ESPHome `canbus` platform
(`mcp2515`, `mcp2518fd`, `esp32_can`, ...).

| Component | Role | Status |
|-----------|------|--------|
| [`vecan`](#the-vecan-hub) | Hub: address claim, paced transmit queue, VREG framing, fast packets, dispatch, device discovery | unit and host tested |
| [`smartsolar`](#smartsolar-mppt-150xx) | BlueSolar / SmartSolar **MPPT 150/xx** with a VE.Can port: sensors, text sensors, binary sensors, writable settings | host tested, not yet tested on a real charger |
| [`multirs`](#multirs-multi-rs-solar-experimental) | **Multi RS Solar**: battery, AC in/out, PV, yield, state, UPS / generator settings, mode | **experimental**, register scales are assumptions |

Detailed per-component pages: [`smartsolar/README.md`](../smartsolar/README.md), [`multirs/README.md`](../multirs/README.md).

```
 ESP32 ── SPI ── MCP2515 ── CAN H/L ══════ VE.Can bus ══════ MPPT 150/xx   (address 0x20, for example)
                                   (250 kbit/s, 120 Ω at both ends)  ├──── Multi RS Solar (address 0x40)
                                                                      └──── Cerbo GX (optional, address 0xE1)
  vecan (hub) ── smartsolar (address 0x20)
              └─ multirs    (address 0x40)
```

## Contents

- [Quick start](#quick-start)
- [The `vecan` hub](#the-vecan-hub)
- [smartsolar (MPPT 150/xx)](#smartsolar-mppt-150xx)
- [multirs (Multi RS Solar, experimental)](#multirs-multi-rs-solar-experimental)
- [Writing to the devices: safety rules](#writing-to-the-devices-safety-rules)
- [Complete example](#complete-example)
- [Protocol notes and limits](#protocol-notes-and-limits)
- [Troubleshooting](#troubleshooting)
- [Verification status](#verification-status)
- [License](#license)

## Quick start

1. **Wire** the MCP2515 module (or any 3.3 V CAN transceiver) to the CAN-H / CAN-L / GND of the VE.Can RJ45 port (check the
   pinout in Victron's VE.Can documentation for your product). The bus needs a 120 Ω termination at both ends.
2. **Find the addresses.** Flash the configuration with `listen_only: true` and `mode: LISTENONLY`. The hub logs
   every Victron node it sees: `Victron device found at address 0x20 (NAME function 150)`.
3. **Declare one device block per Victron device** with that address (`smartsolar:` or `multirs:`), and add the entities you want.
4. **Switch to normal mode** (`listen_only: false`, `mode: NORMAL`) to enable the register polling and the writes.
   In listen-only mode only the values that the devices broadcast on their own (battery, PV, relay bits) are updated.

## The `vecan` hub

It provides everything device components need:

- ISO 11783-5 **address claim** (with contention handling by NAME), so the ESP32 is a well-behaved node on the bus
- a paced **transmit queue** (no request bursts), writes are sent before reads
- Victron **VREG** framing: register requests (one register or a whole 256-register page), register writes, ACK/NACK
  handling, single frames *and* NMEA 2000 fast packets (reception)
- dispatch of standard PGNs and VREG values to the device component bound to a given source address
- **discovery**: every Victron node that announces itself is logged with its address

```yaml
canbus:
  - platform: mcp2515
    id: can_bus
    cs_pin: GPIO5
    can_id: 0              # required by the canbus schema, unused by vecan
    use_extended_id: true  # VE.Can uses 29-bit identifiers
    bit_rate: 250KBPS
    clock: 8MHZ            # crystal of the MCP2515 module (8, 12, 16 or 20 MHZ)
    mode: LISTENONLY       # NORMAL when vecan may transmit

vecan:
  id: vecan_hub
  canbus_id: can_bus
  address: 0xA0            # source address we try to claim (default 0xA0)
  listen_only: false       # true = never transmit (no address claim, no requests)
  tx_interval: 20ms        # minimum spacing between two transmitted frames
```

| Option        | Default | Description |
|---------------|---------|-------------|
| `canbus_id`   | —       | The `canbus` component to use (required). |
| `address`     | `0xA0`  | Preferred source address. If another node already owns it with a higher priority, the next free address (128..247) is taken. |
| `listen_only` | `false` | Passive sniffing: the hub never transmits, so device components only see broadcast values and cannot write. Pair it with `mode: LISTENONLY` on the MCP2515. |
| `tx_interval` | `20ms`  | Minimum delay between two frames sent by the hub. |

Tip: the `canbus` component logs every frame at `DEBUG` level. Keep `logs: canbus: INFO` unless you are debugging.

### What the hub does on the bus

1. 500 ms after boot it sends an ISO request for address claims, then listens for 1.5 s (this is how Victron devices
   get discovered).
2. It claims its address and waits 250 ms before transmitting anything else.
3. Device components ask for registers with `request_vreg(dst, reg)` (an optional mask, e.g. `0xFF00`, requests a whole
   register page) and change them with `write_vreg(dst, reg, value)`. Frames are queued (writes before reads) and sent
   one at a time. The answer, or the confirmation of a write, is broadcast by the device; a refusal is a NACK.

The NAME used for the address claim carries the "not registered" manufacturer code (2047), a unique identity derived
from the MAC address and the marine industry group.

### Writing a device component

```cpp
class MyDevice : public Component, public vecan::VeCanDevice {
  void setup() override { this->hub_->register_device(this); }
  void on_pgn(uint32_t pgn, const uint8_t *data, uint8_t len) override;      // standard PGNs
  void on_vreg(uint16_t reg, const uint8_t *data, uint16_t len) override;    // VREG values
  void on_vreg_nack(uint16_t reg, uint16_t code) override;                   // refused requests / writes
};
```

Only frames whose source address equals `set_address()` are forwarded. `vecan_proto.h` has no ESPHome dependency
(ID packing, VREG frames, fast-packet reassembly, decoders) and is unit-tested with plain `g++`.

## smartsolar (MPPT 150/xx)

BlueSolar / SmartSolar MPPT 150/xx chargers with a VE.Can port. Live values are broadcast by the charger as standard
NMEA 2000 PGNs and are simply listened to; everything else is read from Victron registers (VREGs) requested every
`poll_interval`. Only the registers behind the entities you configure are requested. A register the charger refuses
with a NACK is logged once and not polled again; a value reported as "not available" is published as `NaN`.

```yaml
smartsolar:
  id: mppt1
  vecan_id: vecan_hub
  address: 0x20          # source address of the charger (logged by the hub)
  poll_interval: 10s     # register polling period (default 10s)
  battery_instance: 0    # NMEA 2000 battery instance carrying the battery side in PGN 127508
  pv_instance: 1         # ... and the PV side (must differ from battery_instance)
```

Several chargers can share one bus: add one `smartsolar:` block per charger, each with its own `address`.

### smartsolar entities

All entities are declared under the platform of the same name with `smartsolar_id: <id>`.

**`sensor`** (23)

| Key | Source | Unit |
|-----|--------|------|
| `battery_voltage` | PGN 127508, `battery_instance` | V |
| `battery_current` | PGN 127508, `battery_instance` | A |
| `battery_power` | computed (V × I) | W |
| `battery_temperature` | PGN 127508, `battery_instance` | °C |
| `pv_voltage` | PGN 127508, `pv_instance` | V |
| `pv_current` | PGN 127508, `pv_instance` | A |
| `pv_power` | computed (V × I) | W |
| `energy_today` | VREG `0xEDD3` | kWh |
| `energy_yesterday` | VREG `0xEDD1` | kWh |
| `energy_total` | VREG `0xEDDD` | kWh |
| `max_power_today` | VREG `0xEDD2` | W |
| `max_power_yesterday` | VREG `0xEDD0` | W |
| `internal_temperature` | VREG `0xEDDB` | °C |
| `absorption_voltage` | VREG `0xEDF7` (read only here, see the `number` of the same name to write it) | V |
| `float_voltage` | VREG `0xEDF6` | V |
| `max_charge_current` | VREG `0xEDF0` | A |
| `input_voltage` | VREG `0xEDBB` (PV side as seen by the charger) | V |
| `input_power` | VREG `0xEDBC` | W |
| `output_voltage` | VREG `0xEDD5` (battery side) | V |
| `output_current` | VREG `0xEDD7` | A |
| `output_power` | VREG `0xEDD6` | W |
| `charger_max_current` | VREG `0xEDDF` (rating of the charger) | A |
| `battery_temperature_reg` | VREG `0xEDEC` (temperature sensor, K converted to °C) | °C |

`input_*` and `output_*` are registers that Victron defines for the HEX protocol; some models may not have them (they
are then NACKed once and no longer polled). They are an alternative to the PGN based `pv_*` / `battery_*` entities,
handy when the instance numbers of the PGNs are not what you expect.

**`text_sensor`** (7)

| Key | Source | Values |
|-----|--------|--------|
| `state` | VREG `0x0201` | Off, Low power, Fault, Bulk, Absorption, Float, Storage, Equalize, ... (v23 table) |
| `error` | VREG `0xEDDA` | charger error code as text (v23 table) |
| `firmware_version` | VREG `0x0102` | e.g. `1.23`, `1.23-beta-4`, read once |
| `model` | VREG `0x010B` | product name, read once |
| `serial_number` | VREG `0x010A` | read once |
| `tracker_mode` | VREG `0xEDB3` | Off, Limited, MPP tracking |
| `additional_state` | VREG `0xEDD4` | active items, e.g. "Temperature dimming", or "None" |

**`binary_sensor`** (5), from PGN 127501 (binary status, BlueSolar MPPT 150/70 and 150/85 layout)

| Key | Binary status |
|-----|---------------|
| `relay` | 1 |
| `alarm` | 2 |
| `low_voltage` | 3 |
| `high_voltage` | 4 |
| `solar_activity` | 5 (daylight / PV active) |

**`number`** (4, writable, see [safety rules](#writing-to-the-devices-safety-rules))

| Key | VREG | Unit | Enforced range |
|-----|------|------|----------------|
| `absorption_voltage` | `0xEDF7` (un16, 0.01 V) | V | YAML `min_value`..`max_value`, and 5..70 V |
| `float_voltage` | `0xEDF6` (un16, 0.01 V) | V | same, and must not exceed the absorption voltage |
| `equalization_voltage` | `0xEDF4` (un16, 0.01 V) | V | same as absorption |
| `max_charge_current` | `0xEDF0` (un16, 0.1 A) | A | YAML `min_value`..`max_value`, and 0..100 A |

`min_value` and `max_value` are **mandatory** on every `number`: they are the limits of *your* battery.

**`select`** (1, writable)

| Key | VREG | Options |
|-----|------|---------|
| `battery_type` | `0xEDF1` (un8) | the entries of the `types` map you give (`name: register value`); default only `"User defined": 255`. The predefined types are charger specific, see the charger manual. |

**`switch`** (1, writable)

| Key | VREG | Behaviour |
|-----|------|-----------|
| `charger` | `0x0200` device mode (un8) | off = 4; on = the last non-off mode the charger reported (1 by default) |

Per Victron's register document (v23), the charge-algorithm settings can only be changed when the **battery type is
"user defined" (255)**, otherwise the charger refuses the write (NACK, logged). Some chargers also ignore them when a
physical switch or a BMS controls the charging.

```yaml
sensor:
  - platform: smartsolar
    smartsolar_id: mppt1
    battery_voltage:
      name: ${name}_battery_voltage
    pv_power:
      name: ${name}_pv_power

number:
  - platform: smartsolar
    smartsolar_id: mppt1
    absorption_voltage:
      name: ${name}_absorption_voltage_setpoint
      min_value: 52.0
      max_value: 58.4
```

## multirs (Multi RS Solar, experimental)

> **Experimental, never tested on a real Multi RS.** It was written from Victron's public register list and from
> community reports. Which registers a Multi RS answers, and their scales, are **assumptions**. Writes are disabled
> by default and the component ships discovery helpers.

Battery values are broadcast as PGN 127508; everything else is read from registers every `poll_interval`.

```yaml
multirs:
  id: rs1
  vecan_id: vecan_hub
  address: 0x40              # logged by the hub
  poll_interval: 10s
  battery_instance: 0        # NMEA 2000 battery instance in PGN 127508
  write_enabled: false       # default: nothing is ever written
  log_unknown_registers: false
  scan_pages: []             # e.g. [0x2200, 0xD000]
```

| Option | Default | Description |
|--------|---------|-------------|
| `address` | — | Source address of the Multi RS (required). |
| `poll_interval` | `10s` | Register polling period. |
| `battery_instance` | `0` | NMEA 2000 battery instance carrying the battery values. |
| `write_enabled` | `false` | Allow the switches and the select to write to the device. |
| `log_unknown_registers` | `false` | Log (INFO) the registers the component does not know. |
| `scan_pages` | `[]` | Register pages (multiples of `0x100`) to request three times with the "whole page" mask; every register received is logged as `SCAN register 0x.... (n bytes): hex`. |

### multirs entities

All entities are declared under the platform of the same name with `multirs_id: <id>`.

**`sensor`** (20). The scales of the register based sensors are assumptions: correct them with a `multiply:` filter.
Only `0x2200` / `0x2201` / `0x2205` have a Victron-documented definition (VE.Direct Phoenix Inverter HEX document, a different
product family); the AC input registers and the other AC output ones are unconfirmed. Venus OS's VE.Can driver is not open source.

| Key | Source | Assumed scale | Unit |
|-----|--------|---------------|------|
| `battery_voltage`, `battery_current`, `battery_power`, `battery_temperature` | PGN 127508 | decoded as NMEA 2000 | V, A, W, °C |
| `ac_in_voltage` | VREG `0x2230` (sn16) | 0.01 | V |
| `ac_in_current` | VREG `0x2231` (sn16) | 0.1 | A |
| `ac_in_power` | VREG `0x2234` (sn32) | 1 | W |
| `ac_in_apparent_power` | VREG `0x2235` (sn32) | 1 | VA |
| `ac_in_frequency` | VREG `0x2238` (un16) | 0.01 | Hz |
| `ac_out_voltage` | VREG `0x2200` (sn16) | 0.01 | V |
| `ac_out_current` | VREG `0x2201` (sn16) | 0.1 | A |
| `ac_out_power` | VREG `0x2204` (sn32) | 1 | W |
| `ac_out_apparent_power` | VREG `0x2205` (sn32) | 1 | VA |
| `ac_out_frequency` | VREG `0x2208` (un16) | 0.01 | Hz |
| `pv_voltage` | VREG `0xEDBB` (un16) | 0.01 | V |
| `pv_power` | VREG `0xEDBC` (un32) | 0.01 | W |
| `energy_today` | VREG `0xEDD3` (un32) | 0.01 | kWh |
| `energy_yesterday` | VREG `0xEDD1` (un32) | 0.01 | kWh |
| `energy_total` | VREG `0xEDDD` (un32) | 0.01 | kWh |
| `internal_temperature` | VREG `0xEDDB` (sn16) | 0.01 | °C |

**`text_sensor`** (5)

| Key | Source |
|-----|--------|
| `state` | VREG `0x0201` (generic Victron device state table) |
| `error` | VREG `0xEDDA` (charger error table: inverter specific codes are shown as "Unknown") |
| `firmware_version` | VREG `0x0102`, read once |
| `model` | VREG `0x010B`, read once |
| `serial_number` | VREG `0x010A`, read once |

**`binary_sensor`** (5): `charging`, `inverting`, `fault` (from state `0x0201`), `ac_in_connected` (`0x0204`, active AC
input) and `remote_control` (`0x0202` bit 0).

**`switch`** (3, writable, need `write_enabled: true`). All three are 2-bit fields of register `0xD067`
("AC input 1 control behaviour": 1 = yes, 2 = no, 0 = not applicable).

| Key | Bits of `0xD067` |
|-----|------------------|
| `ups_function` | 0-1 |
| `generator_load_moderation` | 2-3 |
| `weak_ac_input` | 4-5 |

A switch changes only its own field (read-modify-write) and is refused until the register has been read once.
Community reports say Victron's own `vreg` tool refuses to write this register while a raw CAN frame is accepted: this
component sends a raw VREG write, which is **unverified** on a real unit.

**`number`** (1, writable, needs `write_enabled: true`)

| Key | VREG | Unit | Behaviour |
|-----|------|------|-----------|
| `ac_in_current_limit` | `0x0214` (un16, 0.1 A), shows the active limit `0x0210` | A | Written after the "remote control used" handshake (`0x0202` bit 0), only inside the device's min..max (`0x0211` / `0x0212`), never 0. `min_value` / `max_value` are mandatory in YAML. |

**`select`** (1, writable, needs `write_enabled: true`)

| Key | VREG | Options |
|-----|------|---------|
| `mode` | `0x0200` (un8) | Charger only (1), Inverter only (2), On (3), Off (4), Eco (5); values are an assumption. "Off" really switches the device off. |

Not covered: number entities for the charge limits (unknown scales), the ESS power limits `0xD09F` / `0xD0A0` (60 s timeout,
need periodic refresh), and AC input 2.

### Verifying your Multi RS

1. Start in `listen_only` mode: the battery sensors and the device address appear without transmitting.
2. Switch to normal mode and compare every sensor with VictronConnect or the Cerbo.
3. Fix a wrong scale in YAML, no recompile of the component needed:
   ```yaml
   ac_out_power:
     name: ${name}_ac_out_power
     filters:
       - multiply: 0.1
   ```
4. Discover what your unit really answers with `scan_pages: [0x2200, 0xD000]` and `log_unknown_registers: true`.
   Whether a Multi RS answers whole-page requests is not verified either.
5. Only when everything reads correctly, set `write_enabled: true`.

## Writing to the devices: safety rules

Settings live in the **non-volatile memory** of the devices and are meant for occasional configuration, never for
continuous regulation. A wrong battery voltage can damage a battery. Both device components apply these rules:

- Writing needs a transmitting hub: it is refused in `listen_only` and while the address claim is running.
- `multirs` never writes unless `write_enabled: true`; its AC input current limit is only written inside the range the device reports, after the `0x0202` handshake; `smartsolar` writes only through the `number` / `switch` you declare.
- A value equal to the one the device already reports is never written.
- A register is written at most once every **10 s** (`smartsolar` also debounces number changes for 1.5 s, so dragging a
  slider results in one write).
- Hard limits apply whatever the YAML says (`smartsolar`: 5..70 V and 0..100 A, float ≤ absorption).
- The entity is **only updated once the device confirms** (it broadcasts the register with its new value). If nothing
  arrives within 2 s the register is read back; if the device still has another value, an error is logged and the entity
  returns to the real value. A NACK (for example `0x8300` value out of range) does the same.
- Do not drive these entities from a fast automation loop.
- A Cerbo GX is normally the system master. Do not write settings that the GX also manages (DVCC, charge limits...).

Write frame layout (single frame, sent to the device address): `66 99 regL regH v0 v1 v2 v3`.
Example, absorption 58.00 V: `66 99 F7 ED A8 16 00 00`. NACK codes seen in the documentation: `0x8000` invalid request /
unknown register, `0x8100` not supported, `0x8200` parameter error, `0x8300` out of range, `0x8600` not initialised,
`0xC001` controlled by another panel.

## Complete example

```yaml
substitutions:
  name: victron

esp32:
  board: esp32dev
  framework:
    type: esp-idf
    version: 'dev'

external_components:
  - source: github://SeByDocKy/myESPhome
    components: [vecan, smartsolar, multirs]
    refresh: 10s

logger:
  level: DEBUG
  logs:
    canbus: INFO

spi:
  clk_pin: GPIO18
  miso_pin: GPIO19
  mosi_pin: GPIO23

canbus:
  - platform: mcp2515
    id: can_bus
    cs_pin: GPIO5
    can_id: 0
    use_extended_id: true
    bit_rate: 250KBPS
    clock: 8MHZ
    mode: LISTENONLY       # NORMAL once the addresses are known and you want to poll / write

vecan:
  id: vecan_hub
  canbus_id: can_bus
  address: 0xA0
  listen_only: true        # false = address claim + register requests

smartsolar:
  id: mppt1
  vecan_id: vecan_hub
  address: 0x20            # <-- logged by the hub

multirs:
  id: rs1
  vecan_id: vecan_hub
  address: 0x40            # <-- logged by the hub

sensor:
  - platform: smartsolar
    smartsolar_id: mppt1
    battery_voltage:
      name: ${name}_mppt_battery_voltage
    pv_power:
      name: ${name}_mppt_pv_power
    energy_today:
      name: ${name}_mppt_energy_today
  - platform: multirs
    multirs_id: rs1
    battery_voltage:
      name: ${name}_rs_battery_voltage
    ac_out_power:
      name: ${name}_rs_ac_out_power

text_sensor:
  - platform: smartsolar
    smartsolar_id: mppt1
    state:
      name: ${name}_mppt_state
  - platform: multirs
    multirs_id: rs1
    state:
      name: ${name}_rs_state
```

## Protocol notes and limits

- Sources: Victron's public *VE.Can registers* document (v23, 2026-09; v20-v22 changed the error codes, device states
  and several registers) and the *Data communication with Victron Energy products* white paper. Victron does not
  publish a register list per product: which registers a given device implements has to be checked on the bus (a
  device answers `0x8000` to a register it does not have).
- VREG proprietary PGN: `0xEF00` (single frame) / `0x1EF00` (fast packet); frame header `66 99`. A request is
  `66 99 01 00 regL regH maskL maskH` (mask `0xFFFF` = one register, `0xFF00` = a whole page).
- Register writes are single frames (up to 4 data bytes). Fast-packet *transmission* is not implemented.
- Fast packets are reassembled for the proprietary VREG PGN only, one packet in flight per source address, up to 96 bytes.
- Standard PGNs used: 127508 (battery status) and 127501 (binary status).

## Troubleshooting

| Symptom | Check |
|---------|-------|
| `No frame received from address 0x.. yet` after 30 s | Address (see `Victron device found` logs), 250 kbit/s, MCP2515 `clock`, wiring CAN-H / CAN-L, 120 Ω at both ends. |
| Only battery / PV / relay values update | The hub is in `listen_only`: only broadcast values are available. Switch to normal mode. |
| `pv_*` stay empty | Newer models may map PV to another instance: sniff in `listen_only` and adjust `battery_instance` / `pv_instance`. |
| An entity stays "unknown" | The device NACKed the register (logged once, then not polled again), or it reports "not available". |
| `Register 0x.... was NOT changed` | The device accepted the frame but kept another value: battery type not "user defined", or another controller owns the setting. |
| A `multirs` value is off by a factor | Wrong assumed scale: add a `multiply:` filter. |
| Log flooded by frames | Keep `logs: canbus: INFO` (the `canbus` component logs every frame at DEBUG). |

## Verification status

- Unit tests of the protocol helpers (`vecan_proto.h`) replay the frames given as examples in Victron's register document.
- A native (host) end-to-end run against a scripted fake MPPT at `0x20` and a fake Multi RS at `0x40` covers: address
  claim, discovery, broadcast decoding, register requests, fast-packet strings, NACK handling, frames of other devices
  being ignored, confirmed and refused writes, a write not applied by the device, switch/select spacing, and the
  `write_enabled: false` guard.
- An automatic check keeps the entity "kind" numbers of the C++ enums and of the Python platform files in sync.
- **Not yet tested on real hardware (ESP32 and real MPPT / Multi RS).** The write format and the register ids come from
  Victron's public documents; the `multirs` registers, scales and mode values are assumptions to be confirmed on a unit.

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
