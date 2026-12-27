# daren_bms

One battery pack on a [`daren`](../daren/README.md) bus. Read only.

```yaml
daren_bms:
  - id: pack1
    daren_id: daren_bus
    address: 0x01
    update_interval: 5s
    slow_update_interval: 60s
```

| Option | Default | Description |
|---|---|---|
| `address` | `0x01` | Address set by the DIP switches (0-15) |
| `update_interval` | `5s` | Realtime data (service 0x42) |
| `slow_update_interval` | `60s` | Capacity totals (0xB0) and protection counters (0x83) |
| `swap_mosfet_bits` | `false` | Swap the charge/discharge MOSFET bits (see below) |

All entities are optional. Each platform takes `daren_bms_id`.

## Entities

### Sensors

| Key | Description |
|---|---|
| `voltage` | Voltage (V) |
| `current` | Current (A) |
| `power` | Power (W) |
| `state_of_charge` | State of charge (%) |
| `state_of_health` | State of health (%) |
| `remaining_capacity` | Remaining capacity (Ah) |
| `full_capacity` | Full capacity (Ah) |
| `cycle_count` | Cycle count |
| `min_cell_voltage` | Min cell voltage (V) |
| `max_cell_voltage` | Max cell voltage (V) |
| `delta_cell_voltage` | Delta cell voltage (V) |
| `ambient_temperature` | Ambient temperature (°C) |
| `pack_temperature` | Pack temperature (°C) |
| `mos_temperature` | Mosfet temperature (°C) |
| `design_capacity` | Design capacity (Ah) |
| `total_charge_capacity` | Total charge capacity (Ah) |
| `total_discharge_capacity` | Total discharge capacity (Ah) |
| `total_charge_energy` | Total charge energy (kWh) |
| `total_discharge_energy` | Total discharge energy (kWh) |
| `overcharge_protection_count` | Overcharge protection count |
| `overdischarge_protection_count` | Overdischarge protection count |
| `overcurrent_protection_count` | Overcurrent protection count |
| `temperature_protection_count` | Temperature protection count |
| `short_circuit_protection_count` | Short circuit protection count |
| `mos_temperature_protection_count` | Mosfet temperature protection count |
| `ambient_high_temperature_protection_count` | Ambient high temperature protection count |
| `ambient_low_temperature_protection_count` | Ambient low temperature protection count |
| `cell_voltage_1` ... `cell_voltage_16` | Cell voltages (V) |
| `temperature_1` ... `temperature_4` | Cell temperature probes (°C) |

### Binary sensors

| Key | Description |
|---|---|
| `online` | Pack answers (off after 3 missed realtime replies) |
| `charge_mosfet` | Charge MOSFET on |
| `discharge_mosfet` | Discharge MOSFET on |
| `balancing` | At least one cell is balancing |
| `protection` | At least one protection is active |
| `alarm` | At least one alarm is active |

### Text sensors

| Key | Description |
|---|---|
| `serial_number` | Pack serial number |
| `software_version` | BMS software version |
| `model` | Product code, project code and hardware type |
| `alarms` | Active protections and alarms in clear text, or `none` |
| `balancing_cells` | Numbers of the balancing cells, or `none` |

Current and power are positive while charging and negative while discharging.

## To be confirmed on hardware

- **MOSFET bits**: the BASEN document says bit0 = discharge and bit1 = charge; the
  dbus-serialbattery driver reads them the other way round. Use `swap_mosfet_bits` if needed.
- **Totals**: charge/discharge totals are read as 1 Ah per bit and 0.01 kWh per bit.
  Compare with the PC software.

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
