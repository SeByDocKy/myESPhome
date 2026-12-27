# daren_bms

One Daren / BASEN LiFePO4 battery pack on a [`daren`](../daren/README.md) RS485 bus. **Read only**: nothing is
written to the BMS.

## Configuration

```yaml
daren_bms:
  - id: pack1
    daren_id: daren_bus
    address: 0x01
    update_interval: 5s
    slow_update_interval: 60s

sensor:
  - platform: daren_bms
    daren_bms_id: pack1
    voltage:
      name: ${name}_voltage

binary_sensor:
  - platform: daren_bms
    daren_bms_id: pack1
    online:
      name: ${name}_online

text_sensor:
  - platform: daren_bms
    daren_bms_id: pack1
    alarms:
      name: ${name}_alarms
```

| Option | Type | Default | Description |
|---|---|---|---|
| `id` | ID | generated | ID used by the platforms (`daren_bms_id`) |
| `daren_id` | ID | the only bus | Bus this pack is wired to |
| `address` | 0–15 | `0x01` | Address set by the DIP switches |
| `update_interval` | time | `5s` | Live data period |
| `slow_update_interval` | time | `60s` | Totals and counters period. They are requested on an `update_interval` tick |
| `swap_mosfet_bits` | boolean | `false` | Swap the charge / discharge MOSFET bits |

## RJ45 pinout

RS485 port of the pack (8P8C socket). Front view of the socket, latch notch at the bottom:

```
   +-------------------------+
   |  1  2  3  4  5  6  7  8 |
   |  B  G  B  H  L  G  A  - |
   +----------+   +----------+
              +---+
   B = RS485 B    A = RS485 A    G = GND    H = CAN H    L = CAN L
```

| RJ45 pin | Signal | T568B wire colour | Connect to the RS485 transceiver |
|---|---|---|---|
| 1 | RS485 B | white / orange | B (pin 1 or 3) |
| 2 | GND | orange | GND (pin 2 or 6, recommended) |
| 3 | RS485 B | white / green | B (pin 1 or 3) |
| 4 | CAN H | blue | do not connect |
| 5 | CAN L | white / blue | do not connect |
| 6 | GND | green | GND (pin 2 or 6, recommended) |
| 7 | RS485 A | white / brown | **A** |
| 8 | not connected | brown | – |

Source: manufacturer manuals of DR-type packs. Pinouts vary between pack brands: check with a multimeter
before connecting. The wire colours only apply to a cable wired to T568B. Do not use the RS232 port.

## Entities

### Sensors

All sensors are optional.

#### Live values (service `0x42`, every `update_interval`)

| Key | Description | Unit | Decimals | Device class | State class |
|---|---|---|---|---|---|
| `voltage` | Pack voltage | V | 2 | voltage | measurement |
| `current` | Pack current, > 0 charging, < 0 discharging | A | 2 | current | measurement |
| `power` | Pack voltage × current (computed by the component), same sign as current | W | 1 | power | measurement |
| `state_of_charge` | State of charge (SOC) | % | 2 | battery | measurement |
| `state_of_health` | State of health (SOH) | % | 0 | – | measurement |
| `remaining_capacity` | Remaining capacity | Ah | 2 | – | measurement |
| `full_capacity` | Full charge capacity | Ah | 2 | – | measurement |
| `cycle_count` | Charge cycles | – (count) | 0 | – | total_increasing |

#### Cells (service `0x42`)

| Key | Description | Unit | Decimals | Device class | State class |
|---|---|---|---|---|---|
| `cell_voltage_1` … `cell_voltage_16` | Voltage of each cell (1 mV resolution) | V | 3 | voltage | measurement |
| `min_cell_voltage` | Lowest cell voltage (computed) | V | 3 | voltage | measurement |
| `max_cell_voltage` | Highest cell voltage (computed) | V | 3 | voltage | measurement |
| `delta_cell_voltage` | Highest minus lowest cell voltage (computed) | V | 3 | voltage | measurement |

#### Temperatures (service `0x42`)

| Key | Description | Unit | Decimals | Device class | State class |
|---|---|---|---|---|---|
| `ambient_temperature` | Ambient temperature | °C | 1 | temperature | measurement |
| `pack_temperature` | Average pack temperature | °C | 1 | temperature | measurement |
| `mos_temperature` | MOSFET temperature | °C | 1 | temperature | measurement |
| `temperature_1` … `temperature_4` | Cell temperature probes (0.1 °C resolution) | °C | 1 | temperature | measurement |

#### Capacity and energy totals (service `0xB0`, every `slow_update_interval`)

| Key | Description | Unit | Decimals | Device class | State class |
|---|---|---|---|---|---|
| `design_capacity` | Design capacity | Ah | 2 | – | – |
| `total_charge_capacity` | Cumulated charged capacity ¹ | Ah | 0 | – | total_increasing |
| `total_discharge_capacity` | Cumulated discharged capacity ¹ | Ah | 0 | – | total_increasing |
| `total_charge_energy` | Cumulated charged energy ¹ | kWh | 2 | energy | total_increasing |
| `total_discharge_energy` | Cumulated discharged energy ¹ | kWh | 2 | energy | total_increasing |

¹ Scaling to be confirmed on hardware: read as 1 Ah per bit and 0.01 kWh per bit. The energy values of the
reference example do not match its Ah values, so compare them with the PC software.

#### Protection counters (service `0x83`, every `slow_update_interval`)

| Key | Description | Unit | Decimals | Device class | State class |
|---|---|---|---|---|---|
| `overcharge_protection_count` | Overcharge protection events | – (count) | 0 | – | total_increasing |
| `overdischarge_protection_count` | Overdischarge protection events | – (count) | 0 | – | total_increasing |
| `overcurrent_protection_count` | Overcurrent protection events | – (count) | 0 | – | total_increasing |
| `temperature_protection_count` | Temperature protection events | – (count) | 0 | – | total_increasing |
| `short_circuit_protection_count` | Short circuit protection events | – (count) | 0 | – | total_increasing |
| `mos_temperature_protection_count` | MOSFET temperature protection events | – (count) | 0 | – | total_increasing |
| `ambient_high_temperature_protection_count` | Ambient high temperature protection events | – (count) | 0 | – | total_increasing |
| `ambient_low_temperature_protection_count` | Ambient low temperature protection events | – (count) | 0 | – | total_increasing |

### Binary sensors

No unit (on/off). Updated with every live data reply.

| Key | Description | Device class |
|---|---|---|
| `online` | Pack answers; off after 3 consecutive missed live data replies | connectivity (diagnostic) |
| `charge_mosfet` | Charge MOSFET is on ² | – |
| `discharge_mosfet` | Discharge MOSFET is on ² | – |
| `balancing` | At least one cell is balancing | – |
| `protection` | At least one protection is active | problem |
| `alarm` | At least one alarm or failure is active | problem |

² The BASEN document says FET status bit0 = discharge and bit1 = charge; the dbus-serialbattery driver reads
them the other way round. Set `swap_mosfet_bits: true` if the two states are inverted on your pack.

### Text sensors

No unit.

| Key | Description | Source | Example |
|---|---|---|---|
| `serial_number` | Pack serial number | `0xB0`, at startup | `JD2M02150860 1` |
| `software_version` | BMS software version | `0x51`, at startup | `01.00.02` |
| `model` | Product code, project code, hardware type | `0x51`, at startup | `HUANY04 16S100A T1_G` |
| `alarms` | Active protections and alarms, comma separated, or `none` (cut at 255 characters) | `0x42`, on change | `cell 3 undervoltage alarm` |
| `balancing_cells` | Numbers of the balancing cells, or `none` | `0x42`, on change | `2,7` |

## Protections and alarms

Messages of the `alarms` text sensor. *Protection* messages set the `protection` binary sensor, the others set `alarm`.

| Status word | Bit | Type | Message |
|---|---|---|---|
| voltage | 0 | protection | cell overvoltage protection |
| voltage | 1 | protection | cell undervoltage protection |
| voltage | 2 | protection | pack overvoltage protection |
| voltage | 3 | protection | pack undervoltage protection |
| voltage | 4 | alarm | cell overvoltage alarm |
| voltage | 5 | alarm | cell undervoltage alarm |
| voltage | 6 | alarm | pack overvoltage alarm |
| voltage | 7 | alarm | pack undervoltage alarm |
| voltage | 8 | alarm | cell voltage difference alarm |
| voltage | 13 | protection | blown fuse |
| voltage | 14 | protection | cell voltage difference protection |
| current | 2 | protection | charge overcurrent protection |
| current | 3 | protection | short circuit protection |
| current | 4 | protection | discharge overcurrent 1 protection |
| current | 5 | protection | discharge overcurrent 2 protection |
| current | 6 | alarm | charge overcurrent alarm |
| current | 7 | alarm | discharge overcurrent alarm |
| temperature | 0 | protection | charge high temperature protection |
| temperature | 1 | protection | charge low temperature protection |
| temperature | 2 | protection | discharge high temperature protection |
| temperature | 3 | protection | discharge low temperature protection |
| temperature | 4 | protection | ambient high temperature protection |
| temperature | 5 | protection | ambient low temperature protection |
| temperature | 6 | protection | MOS high temperature protection |
| temperature | 7 | protection | MOS low temperature protection |
| temperature | 8 | alarm | charge high temperature alarm |
| temperature | 9 | alarm | charge low temperature alarm |
| temperature | 10 | alarm | discharge high temperature alarm |
| temperature | 11 | alarm | discharge low temperature alarm |
| temperature | 12 | alarm | ambient high temperature alarm |
| temperature | 13 | alarm | ambient low temperature alarm |
| temperature | 14 | alarm | MOS high temperature alarm |
| temperature | 15 | alarm | MOS low temperature alarm |
| alarm | 0 | alarm | cell differential alarm |
| alarm | 1 | alarm | charge MOS damaged |
| alarm | 2 | alarm | SD card failure |
| alarm | 3 | alarm | SPI failure |
| alarm | 4 | alarm | EEPROM failure |
| alarm | 7 | alarm | low battery |
| alarm | 8 | protection | MOS over temperature protection |
| alarm | 9 | alarm | MOS over temperature alarm |
| alarm | 10 | alarm | current limiting board failure |
| alarm | 11 | alarm | sampling failure |
| alarm | 12 | alarm | battery failure |
| alarm | 13 | alarm | NTC failure |
| alarm | 14 | alarm | charge MOS failure |
| alarm | 15 | alarm | discharge MOS failure |
| FET | 2 | alarm | MOS failure (FET status bit 2) |
| FET | 3 | alarm | MOS failure (FET status bit 3) |

Per-cell flags are reported as `cell <n> overvoltage protection`, `cell <n> undervoltage protection`,
`cell <n> overvoltage alarm` and `cell <n> undervoltage alarm`.

## Offline behaviour

After 3 consecutive missed live data replies, `online` turns off and the live, cell and temperature sensors
are published as unknown (`NaN`). Totals, counters, the other binary sensors and the text sensors keep their
last value.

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
