# srne

Native ESPHome component for **SRNE MPPT solar charge controllers** (ML24xx / ML48xx family) over **Modbus RTU** (RS485).

It replaces the `modbus_controller` YAML package. The hub sits on top of two ESPHome
[`modbus_controller`](https://esphome.io/components/modbus_controller/)s declared in the YAML: a **fast** one
(`modbus_controller_id`) for the main measurements and a **slow** one (`slow_modbus_controller_id`) for the registers
that hardly change. The controllers build the read ranges, poll them and handle the retries and the offline
detection; the entities of the component register themselves with the right controller. Platforms: `sensor`,
`text_sensor`, `binary_sensor`, `number`, `select`, `switch`, `button`.

## Wiring

RS485 transceiver (MAX485 or an auto-direction module) between an ESP32 UART and the RS485 port of the charger.
SRNE default: 9600 baud, 8N1, Modbus address 1.

## Configuration

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [srne]

uart:
  id: uart_srne
  tx_pin: GPIO17
  rx_pin: GPIO16
  baud_rate: 9600

modbus:
  id: modbus_srne
  uart_id: uart_srne
  # flow_control_pin: GPIO4      # transceiver with a DE/RE pin

modbus_controller:
  - id: srne_fast                # main measurements
    modbus_id: modbus_srne
    address: 0x01
    update_interval: 5s
  - id: srne_slow                # registers that hardly change
    modbus_id: modbus_srne
    address: 0x01
    update_interval: 60s

srne:
  id: srne_0
  modbus_controller_id: srne_fast
  slow_modbus_controller_id: srne_slow

sensor:
  - platform: srne
    srne_id: srne_0              # optional with a single controller
    battery_voltage:
      name: ${name}_battery_voltage
    pv_power:
      name: ${name}_pv_power
```

A complete example with every entity is in [`test_srne.yaml`](test_srne.yaml).

### Hub options

| Option | Default | Description |
|---|---|---|
| `modbus_controller_id` | | Fast `modbus_controller`: PV, battery and load measurements, charging mode, faults, load switch |
| `slow_modbus_controller_id` | (fast controller) | Slow `modbus_controller` (same Modbus address, longer `update_interval`): system information, battery parameters, statistics of the day, history. Without it, everything is polled by the fast controller |

The polling period, the retries (`max_cmd_retries`) and the offline handling are options of the
`modbus_controller`s.

### Which controller polls what

| Registers | Content | Controller |
|---|---|---|
| 0x0100-0x010A | SOC, battery, load and PV measurements, load switch | fast |
| 0x0120-0x0122 | charging mode, street light, warnings and errors | fast |
| 0x000A-0x001A | system information | slow |
| 0x010B-0x011E | statistics of the day, history | slow |
| 0xE001-0xE014, 0xE01D | battery parameters, load working mode | slow |

The controllers only read the registers of the configured entities (neighbouring ones are merged in one request).
When the system voltage is changed afterwards (the `battery_voltage_setting` select, or the charger itself), the
coefficient changes and so do the min / max / step of the voltage numbers. Home Assistant only reads them when it lists
the entities, so the hub asks the API clients to reconnect (same mechanism as the `api_resync` component: debounced
by 500 ms, at most one resync every 5 s, nothing when no client is connected). This needs the `api:` component and
nothing else in the YAML.

One second after the boot, both controllers are polled once at once (the slow one does not wait for its `update_interval`), so every entity has a state quickly.

At boot, the hub reads the battery voltage setting (0xE003) at once, before the first poll: the limits of the voltage numbers are right from the first connection of Home Assistant.

After a write, the controller of the register is polled again shortly after: the entity shows what the charger really
holds (and goes back to the old value if it refused the write).

The `status` binary sensor follows the fast controller (online / offline); the component reads the battery SOC
(0x0100) for that, even when no SOC sensor is declared.

## Battery voltage parameters and battery coefficient

The ten battery voltage parameters (0xE005-0xE00E: `over_voltage_threshold`, `charging_voltage_limit`,
`equalizing_charge_voltage`, `boost_voltage`, `float_voltage`, `boost_charging_recovery_voltage`,
`over_discharge_recovery_voltage`, `under_voltage_warning`, `over_discharge_voltage`, `discharge_limit_voltage`) are
stored for a 12 V battery: the voltage is `register x 0.1 V x battery coefficient`, the coefficient being
`system voltage / 12` (12 V: 1, 24 V: 2, 36 V: 3, 48 V: 4).

* The coefficient is deduced from the high byte of register 0xE003 (system voltage setting): there is no restored
  global to keep in sync. The `battery_coefficient` sensor shows it.
* The `number` entities read their value from the controller. Their `min_value` / `max_value` / `step` follow the
  coefficient (12 V limits x coefficient, step 0.1 V x coefficient) as soon as 0xE003 has been read. Home Assistant
  only reads these limits when the device connects: re-sync them (for instance with the `api_resync` component).
* The controller checks the order of the ten values, so a change of one of them always rewrites the ten registers in
  one function 0x10 frame (the nine others being the values read last).
* The `battery_voltage_setting` select changes the high byte of 0xE003 and keeps the low byte (recognized voltage).

## Load output

* `load_on_off_command` switch: writes the load on/off register (0x010A) directly.
* `load_dc_on_off_command` switch (and the `load_on` / `load_off` buttons): the load is put in manual mode
  (0xE01D = 15) first, then switched on 3 s later. Switching off writes 0x010A = 0 then restores the load working
  mode that was active before. Register 0xE01D is read automatically as soon as one of these entities is configured.
  If the previous mode is unknown (the ESP rebooted while the load was in manual mode) it cannot be restored: a
  warning is logged.

## Entities

Every key is optional. Names are free (`name: ${name}_<key>` in the example).

### Sensors

| Key | Register | Unit | Notes |
|---|---|---|---|
| `max_voltage_supported` | 0x000A (mask 0xFF00) | V |  |
| `rated_charging_current` | 0x000A (mask 0x00FF) | A |  |
| `rated_discharging_current` | 0x000B (mask 0xFF00) | A |  |
| `software_version` | 0x0014-0015 | - | raw 32-bit value |
| `hardware_version` | 0x0016-0017 | - | raw 32-bit value |
| `product_serial_number` | 0x0018-0019 | - | raw 32-bit value |
| `modbus_address` | 0x001A (mask 0x00FF) | - |  |
| `battery_soc` | 0x0100 | % |  |
| `battery_voltage` | 0x0101 | V |  |
| `charging_current` | 0x0102 | A |  |
| `device_temperature` | 0x0103 (mask 0x7F00) | °C | bit 15 = sign |
| `battery_temperature` | 0x0103 (mask 0x007F) | °C | bit 7 = sign |
| `load_dc_voltage` | 0x0104 | V |  |
| `load_dc_current` | 0x0105 | A |  |
| `load_dc_power` | 0x0106 | W |  |
| `pv_voltage` | 0x0107 | V |  |
| `pv_current` | 0x0108 | A |  |
| `pv_power` | 0x0109 | W |  |
| `battery_minimum_voltage_today` | 0x010B | V |  |
| `battery_maximum_voltage_today` | 0x010C | V |  |
| `battery_maximum_charging_current_today` | 0x010D | A |  |
| `battery_maximum_discharging_current_today` | 0x010E | A |  |
| `battery_maximum_charging_power_current_today` | 0x010F | W | W |
| `battery_maximum_discharging_power_current_today` | 0x0110 | W | W |
| `energy_generation_today` | 0x0113 | kWh |  |
| `energy_consumption_today` | 0x0114 | kWh |  |
| `total_number_operating_day` | 0x0115 | - |  |
| `total_number_battery_overdischarge` | 0x0116 | - |  |
| `total_number_battery_fullcharge` | 0x0117 | - |  |
| `total_charging_ah_battery` | 0x0118-0119 | Ah |  |
| `total_discharging_ah_battery` | 0x011A-011B | Ah |  |
| `energy_generation_total` | 0x011C-011D | kWh |  |
| `energy_consumption_total` | 0x011E-011F | kWh |  |
| `street_brightness_level` | 0x0120 (mask 0x7F00) | % | bits 14-8 |
| `warnings_and_errors_hi` | 0x0121 | - | raw bit field (see text sensor) |
| `warnings_and_errors_low` | 0x0122 | - | raw bit field (see text sensor) |
| `charging_current_limit` | 0xE001 | A |  |
| `battery_capacity` | 0xE002 | Ah |  |
| `battery_voltage_setting` | 0xE003 (mask 0xFF00) | V |  |
| `battery_voltage_recognized` | 0xE003 (mask 0x00FF) | V |  |
| `battery_type` | 0xE004 | - |  |
| `over_voltage_threshold` | 0xE005 | V | register x 0.1 V x battery coefficient |
| `charging_voltage_limit` | 0xE006 | V | register x 0.1 V x battery coefficient |
| `equalizing_charge_voltage` | 0xE007 | V | register x 0.1 V x battery coefficient |
| `boost_voltage` | 0xE008 | V | register x 0.1 V x battery coefficient |
| `float_voltage` | 0xE009 | V | register x 0.1 V x battery coefficient |
| `boost_charging_recovery_voltage` | 0xE00A | V | register x 0.1 V x battery coefficient |
| `over_discharge_recovery_voltage` | 0xE00B | V | register x 0.1 V x battery coefficient |
| `under_voltage_warning` | 0xE00C | V | register x 0.1 V x battery coefficient |
| `over_discharge_voltage` | 0xE00D | V | register x 0.1 V x battery coefficient |
| `discharge_limit_voltage` | 0xE00E | V | register x 0.1 V x battery coefficient |
| `overdischarge_time_delay` | 0xE010 | s |  |
| `equalizing_charging_time` | 0xE011 | min |  |
| `boost_charging_time` | 0xE012 | min |  |
| `equalizing_charging_interval` | 0xE013 | day |  |
| `temperature_compensation_factor` | 0xE014 | mV/°C/2V | register x -1 |
| `load_working_mode` | 0xE01D | - | raw value (see `load_charging_mode` select) |
| `charging_power` | 0x0101 | W | computed: battery voltage x charging current |
| `pv_battery_ratio` | 0x0101 | % | computed: charging power / PV power |
| `battery_coefficient` | 0xE003 | - | computed: system voltage / 12 V |

### Text sensors

| Key | Register | Content |
|---|---|---|
| `product_model` | 0x000C | ASCII, 8 registers |
| `product_type` | 0x000B (mask 0x00FF) | Controller / Inverter |
| `charging_mode` | 0x0120 (mask 0x00FF) | Charging deactivated / activated, MPPT, Equalizing, Boost, Float, Current limiting |
| `battery_type` | 0xE004 | User defined, Open (FLD), Sealed (SLD), Gel, Lithium |
| `warnings_and_errors_hi` | 0x0121 | `;` separated list of the bits set in 0x0121 |
| `warnings_and_errors_low` | 0x0122 | `;` separated list of the bits set in 0x0122 |

### Binary sensors

| Key | Register | Description |
|---|---|---|
| `load_dc_charging_status` | 0x010A (mask 0x0001) | Load output state (bit 0) |
| `street_light_status` | 0x0120 (mask 0x8000) | Street light state (bit 15) |
| `status` | - | ON while the controller answers on the Modbus bus |

### Numbers

| Key | Register | Unit | Range |
|---|---|---|---|
| `overdischarge_time_delay` | 0xE010 | s | 0 to 120, step 1 |
| `equalizing_charging_time` | 0xE011 | min | 0 to 300, step 10 |
| `boost_charging_time` | 0xE012 | min | 0 to 300, step 10 |
| `equalizing_charging_interval` | 0xE013 | day | 0 to 255, step 5 |
| `temperature_compensation_coefficient` | 0xE014 | mV/°C/2V | -5 to 0, step 1 |
| `charging_current_limit` | 0xE001 | A | 2 to 100, step 2 |
| `battery_capacity` | 0xE002 | Ah | 50 to 1500, step 10 |
| `over_voltage_threshold` | 0xE005 | V | 14 to 16, step 0.1 (12 V battery, x battery coefficient) |
| `charging_voltage_limit` | 0xE006 | V | 14 to 15.5, step 0.1 (12 V battery, x battery coefficient) |
| `equalizing_charge_voltage` | 0xE007 | V | 12 to 14.5, step 0.1 (12 V battery, x battery coefficient) |
| `boost_voltage` | 0xE008 | V | 12 to 14.5, step 0.1 (12 V battery, x battery coefficient) |
| `float_voltage` | 0xE009 | V | 12 to 14.5, step 0.1 (12 V battery, x battery coefficient) |
| `boost_charging_recovery_voltage` | 0xE00A | V | 12 to 14.5, step 0.1 (12 V battery, x battery coefficient) |
| `over_discharge_recovery_voltage` | 0xE00B | V | 11 to 13, step 0.1 (12 V battery, x battery coefficient) |
| `under_voltage_warning` | 0xE00C | V | 11 to 12.6, step 0.1 (12 V battery, x battery coefficient) |
| `over_discharge_voltage` | 0xE00D | V | 10 to 12, step 0.1 (12 V battery, x battery coefficient) |
| `discharge_limit_voltage` | 0xE00E | V | 9.8 to 12, step 0.1 (12 V battery, x battery coefficient) |

All numbers use the `slider` mode by default (`mode:` can be changed).

### Selects

| Key | Register | Options (value) |
|---|---|---|
| `battery_type` | 0xE004 | User defined (0), Open (FLD) (1), Sealed (SLD) (2), Gel (3), Lithium (4) |
| `battery_voltage_setting` | 0xE003 (mask 0xFF00) | 12V (12), 24V (24), 36V (36), 48V (48), User defined (60) |
| `load_charging_mode` | 0xE01D | Sole control, light control over on/off of load, Load turned on by light control and goes off after +1h, Load turned on by light control and goes off after +2h, Load turned on by light control and goes off after +3h, Load turned on by light control and goes off after +4h, ... |

### Switches

| Key | Register | Description |
|---|---|---|
| `load_on_off_command` | 0x010A (mask 0x0001) | Writes 1 / 0 in the load on/off register |
| `load_dc_on_off_command` | 0x010A (mask 0x0001) | Puts the load in manual mode (0xE01D = 15), switches it on 3 s later; off: switches it off, then restores the previous mode |

### Buttons

| Key | Description |
|---|---|
| `refresh` | Reads every register now (static ones included) |
| `load_on` | Same sequence as `load_dc_on_off_command` ON |
| `load_off` | Same sequence as `load_dc_on_off_command` OFF |

## Not in the component

The `globals`, `time` and `total_daily_energy` parts of the former YAML stay in the YAML: the component publishes
`pv_power` and `charging_power`, which are the `power_id` of the `total_daily_energy` sensors (see `test_srne.yaml`).

## License

MIT License

Copyright (c) 2026 e-2-nomy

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
