# indevolt_modbus

Native ESPHome component for **Indevolt** plug & play batteries (SolidFlex / PowerFlex 2000, 3000 and SolidFlex 1200)
read and controlled over **Modbus TCP**, from the official register table of INDEVOLT:
<https://docs.indevolt.com/fr/docs/hardware/open-data/modbus-register-table/>

It sits on top of ESPHome's own `modbus` bus and `modbus_controller`, which poll the battery; `indevolt_modbus` only adds
the entities and the register table. It is **independent of the `indevolt` component**, which talks to the HTTP
"OpenData" API of the battery (port 8080): use one or the other. Running both on the same battery is not recommended:
users report that some HTTP requests change values that Modbus also reads, and that the battery locks up when it
is polled too often. The Modbus map brings what the HTTP API does not have, above all the **grid meter registers** (see
[Feeding an external meter](#feeding-an-external-meter-zero-injection--self-consumption)).

Requires **ESPHome 2026.11.0** or later (`modbus_controller` with `SensorItem` / `WriterEntity`). Modbus TCP also needs
the ESPHome pull request [#20061](https://github.com/esphome/esphome/pull/20061) (`modbus`, `modbus_base` and
`modbus_tcp_uart`), not merged yet: the syntax is the one announced for it. The serial-over-TCP `tcp_uart` component
no longer needs a pull request.

## What the documentation says about the connection

- **Modbus TCP**: port **8899** (not 502), slave address **1**, function codes `0x03`, `0x06` and `0x10`.
- **Modbus RTU / RS485**: the battery has the RS485 port, but INDEVOLT's Modbus page says RTU is "not supported yet, coming soon" (no pinout, baud rate or parity given there). The RTU configuration below is **prepared but cannot be tested** until the firmware supports it.
- Modbus is **off by default**: enable it in the INDEVOLT app (the battery can be a server, a client or both).
- Minimum firmware: PowerFlex / SolidFlex 2000 (and Eco) CMS `V140C.0B.0036` + EMS `V1.01.08`; PowerFlex 3000 AC / Hybrid
  and SolidFlex 3000 AC / AC Pro / Hybrid Pro CMS `V140C.09.3036`; SolidFlex 1200 CMS `V140B.09.2036`.
- Requests: at least 1 s between two requests, polling no faster than every 5 s is recommended, "frequent reads can
  affect stability". Every entity you declare is one more register to read: **declare only what you use** (the
  controller merges neighbouring registers into one request, the rest costs one request each).
- The addresses of the table are decimal; some tools show them shifted by one or with a `40001` prefix.

## Installation

The component is transport-agnostic, like `marstek`: RTU or TCP is only what you declare under `modbus:`. The
`indevolt_modbus:` block and the entities are identical.

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [indevolt_modbus]
    refresh: 10s
```

### Modbus TCP (available now)

Real Modbus TCP (MBAP header) goes through `tcp_uart` (the socket seen as a UART) and `modbus_tcp_uart` (RTU <-> MBAP
translation in front of the `modbus` bus). These blocks are what pvbrain2's `device_modbus_tcp.yaml` package declares.

```yaml
external_components:
  - source: github://pr#20061
    components: [modbus, modbus_base, modbus_tcp_uart]
    refresh: 10s

tcp_uart:
  - id: modbus_0_link
    host: 192.168.1.60        # IP address given to the battery by your router
    port: 8899                # INDEVOLT's Modbus TCP port (not 502)

modbus_tcp_uart:
  - id: modbus_0_uart
    tcp_uart_id: modbus_0_link

modbus:
  - id: modbus_0
    uart_id: modbus_0_uart
    send_wait_time: 1000ms    # >= 1 s between two requests
    turnaround_time: 1000ms
```

### Modbus RTU (RS485): prepared, waiting for the firmware

Through an RS485 <-> TTL converter on the RS485 port of the battery. **The serial parameters are not documented yet**:
9600 8N1 below is a placeholder, check the INDEVOLT documentation when RTU is released (swap A and B if nothing
answers). The same 1 s spacing between requests is assumed.

```yaml
uart:
  id: uart_0
  tx_pin: GPIO17
  rx_pin: GPIO16
  baud_rate: 9600
  stop_bits: 1
  parity: NONE

modbus:
  - id: modbus_0
    uart_id: uart_0
    send_wait_time: 1000ms
    turnaround_time: 1000ms
```

The RTU register map is assumed identical to the TCP one.

### The battery

```yaml
modbus_controller:
  - id: ind_fast
    address: 1
    modbus_id: modbus_0          # the bus declared above (RTU uart or tcp_uart + modbus_tcp_uart)
    update_interval: 10s
  - id: ind_slow                 # optional: energies, versions, settings are polled less often
    address: 1
    modbus_id: modbus_0
    update_interval: 120s

indevolt_modbus:
  id: ind
  modbus_controller_id: ind_fast
  slow_modbus_controller_id: ind_slow   # optional
```

See `test_indevolt_modbus_tcp.yaml` and `test_indevolt_modbus_rtu.yaml` in this directory and the package `code/device_indevolt_modbus.yaml`.

## Conventions

- **Battery power**: positive = charging, negative = discharging (`battery_power` is the register 6564 x -1: the table
  says "positive = discharging"). `inv_power` (register 174) is already positive when the battery charges from the AC.
- **Energies** are published in **kWh** (the registers are in Wh).
- **Packs**: `mb_` is the master module (the power module and its integrated pack), `pack0` .. `pack4` are the slave
  packs 1 .. 5 of the table (the same naming as the `indevolt` component).
- 32-bit values (energies, cycles, `meter_power`) are read **high register first**; the documentation does not state
  the word order, check the first readings.
- Entities are **opt-in**: nothing is created unless you list it. The ECO / AC models have no PV input (`mppt_channels`
  is 0 for them): the `pv*` sensors read 0.
- The loop column is the polling class: `fast` entities are read by `modbus_controller_id`, `slow` ones by
  `slow_modbus_controller_id` when it is given.

## Entities

Every platform block carries `indevolt_modbus_id:` pointing at the hub.

### Sensors

| Key | Register | Type | Unit | Scale | Loop |
|---|---|---|---|---|---|
| `home_power` | 154 | S_WORD | W | 1 | fast |
| `inv_power` | 174 | S_WORD | W | 1 | fast |
| `inv_voltage` | 110 | U_WORD | V | 0.1 | fast |
| `inv_current` | 103 | U_WORD | A | 0.1 | fast |
| `inv_frequency` | 116 | U_WORD | Hz | 0.01 | fast |
| `inv_apparent_power` | 118 | S_WORD | VA | 1 | fast |
| `inv_reactive_power` | 120 | S_WORD | var | 1 | fast |
| `inv_power_factor` | 122 | S_WORD |  | 0.001 | fast |
| `ac_output_power` | 1284 | S_WORD | W | 1 | fast |
| `grid_voltage` | 7591 | U_WORD | V | 0.1 | fast |
| `grid_frequency` | 7592 | U_WORD | Hz | 0.01 | fast |
| `bypass_power` | 7553 | S_WORD | W | 1 | fast |
| `pv_power` | 2250 | U_WORD | W | 1 | fast |
| `pv_energy_today` | 124..125 | U_DWORD | kWh | 0.001 | slow |
| `pv_energy_total` | 7512..7513 | U_DWORD | kWh | 0.001 | slow |
| `battery_power` | 6564 | S_WORD | W | -1 | fast |
| `battery_soc` | 7599 | U_WORD | % | 0.1 | fast |
| `battery_charge_energy_total` | 1269..1270 | U_DWORD | kWh | 0.001 | slow |
| `battery_discharge_energy_total` | 1271..1272 | U_DWORD | kWh | 0.001 | slow |
| `battery_charge_energy_today` | 7519..7520 | U_DWORD | kWh | 0.001 | slow |
| `battery_discharge_energy_today` | 7521..7522 | U_DWORD | kWh | 0.001 | slow |
| `remaining_charge_time` | 1282 | U_WORD | min | 1 | slow |
| `remaining_discharge_time` | 1283 | U_WORD | min | 1 | slow |
| `no_full_charge_time` | 7600 | U_WORD | h | 1 | slow |
| `ac_input_energy_total` | 170..171 | U_DWORD | kWh | 0.001 | slow |
| `ac_charge_energy_total` | 7510..7511 | U_DWORD | kWh | 0.001 | slow |
| `ongrid_output_energy_today` | 7549..7550 | U_DWORD | kWh | 0.001 | slow |
| `offgrid_output_energy_today` | 7551..7552 | U_DWORD | kWh | 0.001 | slow |
| `bypass_energy_total` | 196..197 | U_DWORD | kWh | 0.001 | slow |
| `bypass_energy_today` | 198..199 | U_DWORD | kWh | 0.001 | slow |
| `microinverter_energy_total` | 7545..7546 | U_DWORD | kWh | 0.001 | slow |
| `microinverter_energy_today` | 7547..7548 | U_DWORD | kWh | 0.001 | slow |
| `rated_capacity` | 89 | U_WORD | kWh | 0.001 | slow |
| `max_charge_power` | 90 | U_WORD | W | 1 | slow |
| `max_discharge_power` | 91 | U_WORD | W | 1 | slow |
| `rated_output_power` | 81 | U_WORD | W | 1 | slow |
| `max_active_power` | 83 | U_WORD | W | 1 | slow |
| `ongrid_rated_power` | 7541 | U_WORD | W | 1 | slow |
| `offgrid_rated_voltage` | 7537 | U_WORD | V | 1 | slow |
| `offgrid_rated_frequency` | 7538 | U_WORD | Hz | 1 | slow |
| `offgrid_rated_power` | 7539 | U_WORD | W | 1 | slow |
| `mppt_channels` | 78 | U_WORD |  | 1 | slow |
| `mppt_rated_power` | 7540 | U_WORD | W | 1 | slow |
| `max_strings` | 80 | U_WORD |  | 1 | slow |
| `shutdown_count` | 7586 | U_WORD |  | 1 | slow |
| `pv0_current` | 2219 | U_WORD | A | 0.01 | fast |
| `pv0_voltage` | 2220 | U_WORD | V | 0.1 | fast |
| `pv0_power` | 2221 | U_WORD | W | 1 | fast |
| `pv1_current` | 2239 | U_WORD | A | 0.01 | fast |
| `pv1_voltage` | 2240 | U_WORD | V | 0.1 | fast |
| `pv1_power` | 2241 | U_WORD | W | 1 | fast |
| `pv2_current` | 2260 | U_WORD | A | 0.01 | fast |
| `pv2_voltage` | 2261 | U_WORD | V | 0.1 | fast |
| `pv2_power` | 2262 | U_WORD | W | 1 | fast |
| `pv3_current` | 2280 | U_WORD | A | 0.01 | fast |
| `pv3_voltage` | 2281 | U_WORD | V | 0.1 | fast |
| `pv3_power` | 2282 | U_WORD | W | 1 | fast |
| `mb_soc` | 7593 | U_WORD | % | 0.1 | fast |
| `mb_soh` | 6007 | U_WORD | % | 1 | slow |
| `mb_voltage` | 6010 | U_WORD | V | 0.01 | fast |
| `mb_current` | 6108 | S_WORD | A | 0.01 | fast |
| `mb_cycles` | 6008..6009 | U_DWORD |  | 1 | slow |
| `mb_min_cell_temperature` | 6018 | S_WORD | °C | 1 | fast |
| `mb_heater_temperature` | 6594 | S_WORD | °C | 1 | fast |
| `mb_heater_power` | 6595 | U_WORD | W | 1 | fast |
| `pack0_soc` | 7594 | U_WORD | % | 0.1 | fast |
| `pack0_soh` | 6119 | U_WORD | % | 1 | slow |
| `pack0_voltage` | 6122 | U_WORD | V | 0.01 | fast |
| `pack0_current` | 6220 | S_WORD | A | 0.01 | fast |
| `pack0_cycles` | 6120..6121 | U_DWORD |  | 1 | slow |
| `pack0_min_cell_temperature` | 6130 | S_WORD | °C | 1 | fast |
| `pack0_heater_temperature` | 6626 | S_WORD | °C | 1 | fast |
| `pack0_heater_power` | 6627 | U_WORD | W | 1 | fast |
| `pack1_soc` | 7595 | U_WORD | % | 0.1 | fast |
| `pack1_soh` | 6231 | U_WORD | % | 1 | slow |
| `pack1_voltage` | 6234 | U_WORD | V | 0.01 | fast |
| `pack1_current` | 6332 | S_WORD | A | 0.01 | fast |
| `pack1_cycles` | 6232..6233 | U_DWORD |  | 1 | slow |
| `pack1_min_cell_temperature` | 6242 | S_WORD | °C | 1 | fast |
| `pack1_heater_temperature` | 6658 | S_WORD | °C | 1 | fast |
| `pack1_heater_power` | 6659 | U_WORD | W | 1 | fast |
| `pack2_soc` | 7596 | U_WORD | % | 0.1 | fast |
| `pack2_soh` | 6343 | U_WORD | % | 1 | slow |
| `pack2_voltage` | 6346 | U_WORD | V | 0.01 | fast |
| `pack2_current` | 6444 | S_WORD | A | 0.01 | fast |
| `pack2_cycles` | 6344..6345 | U_DWORD |  | 1 | slow |
| `pack2_min_cell_temperature` | 6354 | S_WORD | °C | 1 | fast |
| `pack2_heater_temperature` | 6690 | S_WORD | °C | 1 | fast |
| `pack2_heater_power` | 6691 | U_WORD | W | 1 | fast |
| `pack3_soc` | 7597 | U_WORD | % | 0.1 | fast |
| `pack3_soh` | 6455 | U_WORD | % | 1 | slow |
| `pack3_voltage` | 6458 | U_WORD | V | 0.01 | fast |
| `pack3_current` | 6556 | S_WORD | A | 0.01 | fast |
| `pack3_cycles` | 6456..6457 | U_DWORD |  | 1 | slow |
| `pack3_min_cell_temperature` | 6466 | S_WORD | °C | 1 | fast |
| `pack3_heater_temperature` | 6722 | S_WORD | °C | 1 | fast |
| `pack3_heater_power` | 6723 | U_WORD | W | 1 | fast |
| `pack4_soc` | 7598 | U_WORD | % | 0.1 | fast |
| `pack4_soh` | 6730 | U_WORD | % | 1 | slow |
| `pack4_voltage` | 6733 | U_WORD | V | 0.01 | fast |
| `pack4_current` | 6831 | S_WORD | A | 0.01 | fast |
| `pack4_cycles` | 6731..6732 | U_DWORD |  | 1 | slow |
| `pack4_min_cell_temperature` | 6741 | S_WORD | °C | 1 | fast |
| `pack4_heater_temperature` | 6866 | S_WORD | °C | 1 | fast |
| `pack4_heater_power` | 6867 | U_WORD | W | 1 | fast |

### Binary sensors

| Key | Register | On when | Loop |
|---|---|---|---|
| `modbus_connection` | -- | the hub: the battery answers | -- |
| `fault_active` | 140..141 | any bit set | fast |
| `bypass_mode_microinverter` | 7554 | register != 0 | slow |
| `mb_heating` | 6593 | register != 0 | fast |
| `pack0_heating` | 6625 | register != 0 | fast |
| `pack1_heating` | 6657 | register != 0 | fast |
| `pack2_heating` | 6689 | register != 0 | fast |
| `pack3_heating` | 6721 | register != 0 | fast |
| `pack4_heating` | 6865 | register != 0 | fast |

### Text sensors

| Key | Register | Decoding | Loop |
|---|---|---|---|
| `system_state` | 138 | states | fast |
| `battery_state` | 6563 | states | fast |
| `bypass_mode` | 7554 | states | slow |
| `fault` | 140..141 | bits | fast |
| `grid_standard` | 7240 | states | slow |
| `ems_version` | 70 | version3 | slow |
| `inverter_version` | 72 | version2 | slow |
| `mppt_version` | 73 | version3 | slow |
| `modbus_version` | 7534 | version1 | slow |
| `mb_sn` | 6022..6029 | char | slow |
| `mb_dcdc_state` | 6588 | states | fast |
| `mb_bms_version` | 71 | version3 | slow |
| `pack0_sn` | 6134..6141 | char | slow |
| `pack0_dcdc_state` | 6620 | states | fast |
| `pack0_bms_version` | 93 | version3 | slow |
| `pack0_dcdc_version` | 92 | version3 | slow |
| `pack1_sn` | 6246..6253 | char | slow |
| `pack1_dcdc_state` | 6652 | states | fast |
| `pack1_bms_version` | 95 | version3 | slow |
| `pack1_dcdc_version` | 94 | version3 | slow |
| `pack2_sn` | 6358..6365 | char | slow |
| `pack2_dcdc_state` | 6684 | states | fast |
| `pack2_bms_version` | 97 | version3 | slow |
| `pack2_dcdc_version` | 96 | version3 | slow |
| `pack3_sn` | 6470..6477 | char | slow |
| `pack3_dcdc_state` | 6716 | states | fast |
| `pack3_bms_version` | 99 | version3 | slow |
| `pack3_dcdc_version` | 98 | version3 | slow |
| `pack4_sn` | 6745..6752 | char | slow |
| `pack4_dcdc_state` | 6860 | states | fast |
| `pack4_bms_version` | 10001 | version3 | slow |
| `pack4_dcdc_version` | 10000 | version3 | slow |

### Numbers (read / write)

| Key | Register | Type | Range | Loop |
|---|---|---|---|---|
| `meter_power` | 1247..1248 | S_DWORD | -100000 .. 100000 W | fast |
| `realtime_power` | 1151 | U_WORD | 0 .. 10800 W | fast |
| `realtime_end_soc` | 1152 | U_WORD | 0 .. 100 % | fast |
| `feed_in_power_limit` | 1146 | U_WORD | 0 .. 10800 W | fast |
| `ac_max_discharge_power` | 1147 | U_WORD | 0 .. 3600 W | fast |
| `ac_charge_speed` | 1138 | U_WORD | 100 .. 10800 W | fast |
| `backup_soc` | 1142 | U_WORD | 0 .. 100 % | fast |
| `offgrid_backup_soc` | 1154 | U_WORD | 5 .. 100 % | fast |
| `standby_timeout` | 1140 | U_WORD | 0 .. 255 h | slow |
| `smart_socket_power` | 7239 | U_WORD | 0 .. 3600 W | slow |
| `force_full_charge_interval` | 7268 | U_WORD | 0 .. 60 d | slow |
| `forced_ac_charge_power` | 7270 | U_WORD | 100 .. 2400 W | slow |

### Selects (read / write)

| Key | Register | Options | Loop |
|---|---|---|---|
| `system_mode` | 1144 | 1 = Self-consumption, 4 = Real-time control, 6 = User-defined | fast |
| `realtime_order` | 1150 | 0 = Standby, 1 = Charge, 2 = Discharge | fast |
| `led_light` | 7265 | 0 = Off, 1 = On, 2 = Half brightness | slow |

### Switches (read / write)

| Key | Register | Off / on value | Loop |
|---|---|---|---|
| `meter_state` | 1246 | 0 / 1 | fast |
| `grid_charging` | 1143 | 0 / 1 | fast |
| `bypass` | 7266 | 0 / 1 | slow |
| `key_load` | 7267 | 0 / 1 | slow |
| `counter_current_charge` | 7272 | 0 / 1 | slow |
| `smart_socket` | 7238 | 0 / 1 | slow |
| `full_charge_calibration` | 7271 | 0 / 1 | slow |

## Feeding an external meter (zero injection / self-consumption)

The table has two **read / write** registers for the grid meter: `meter_power` (1247, signed 32-bit, W, "Meter phase U
power") and `meter_state` (1246, 0 = disconnected, 1 = connected). In the `Self-consumption` system mode
(`system_mode`) the battery regulates on the meter it sees. A battery without its own meter (or CT) can therefore
be given the measure of **your** meter (Shelly, Linky, JSY...).

### Directly from a sensor of the same ESP32: `power_grid`

When the meter is read by this ESP32 too, give the id of its sensor to the hub: the value is written straight to the
register, with no Home Assistant round trip and no `number.set`.

```yaml
sensor:
  - platform: template            # any sensor of this ESP32 (shelly, jsy, teleinfo, ...)
    id: grid_power
    unit_of_measurement: W        # + = import from the grid
    ...

indevolt_modbus:
  id: ind
  modbus_controller_id: ind_fast
  power_grid: grid_power          # optional
  power_grid_invert: false        # optional, set true if the battery expects positive = export
  power_grid_enable_meter: true   # optional, write meter_state = 1 before the first value
```

- **Event driven**: every new value of the sensor is written to the register **at once**; the rate of your meter is
  the pace (there is no interval option). The write is one "write multiple registers" frame (signed 32-bit, high
  register first, rounded to the watt).
- **Latest value wins**: if the meter updates faster than the bus can send (the battery wants >= 1 s between two
  requests, see `send_wait_time` of the `modbus` bus), the values that arrive while a write is still waiting in the
  queue are dropped except the newest one, which leaves right after the previous frame. The queue never grows and
  the battery always gets the freshest measure.
- After every (re)connection of the battery, `meter_state` is set to 1 first (unless `power_grid_enable_meter:
  false`), then the value follows.
- Nothing is written while the battery does not answer, nor for a NaN value. If the meter stops publishing, nothing
  is sent either (no keep-alive): if the battery turns out to need one, say so and it can be added.
- With `power_grid` set, do not also write `meter_power` / `meter_state` from Home Assistant.

### From Home Assistant: `meter_power` number

Without `power_grid`, the same registers are available as the `meter_power` number and the `meter_state` switch:

```yaml
sensor:
  - platform: homeassistant
    id: grid_power
    entity_id: sensor.grid_power       # + = import from the grid
    on_value:
      then:
        - number.set:
            id: ind_meter_power
            value: !lambda 'return x;'

number:
  - platform: indevolt_modbus
    indevolt_modbus_id: ind
    meter_power:
      id: ind_meter_power
      name: ${name}_meter_power
```

What the documentation does **not** say, to be checked on a real battery before relying on it: how the battery arbitrates
between this value and a meter it measures itself, the sign convention (assumed: positive = import, hence
`power_grid_invert`), whether a timeout makes the battery fall back when the value is not refreshed, and whether the
write goes to flash (users report the question is unanswered): so a meter publishing every second
means one write per second: slow the sensor down (`throttle`, `update_interval`) if the battery does not need more.

## Real-time control

`system_mode` = `Real-time control`, then `realtime_order` (standby / charge / discharge), `realtime_power` (W, 0-3600
for one unit, 0-10800 in parallel) and `realtime_end_soc` (%). They are three separate registers, unlike the HTTP API
where one command carries the three values: set the power and the SOC before the order.

## Power outputs (control loops)

The `output` platform exposes the charge and discharge power as two float outputs (0.0 .. 1.0), the form expected by
a regulator such as [`dualpidplug`](../dualpidplug/README.md). It uses the real-time control registers.

> **Important: set `auto_realtime_control: true` to use the outputs.** The real-time commands only act in the
> `Real-time control` system mode. The default is `false`: the outputs then do nothing (a warning is logged) unless
> `system_mode` has been set to `Real-time control` by hand.

```yaml
indevolt_modbus:
  id: ind
  modbus_controller_id: ind_fast
  auto_realtime_control: true   # REQUIRED for the power outputs (default: false)
  max_charge_power: 800         # W of charge_power at 1.0
  max_discharge_power: 800      # W of discharge_power at 1.0

output:
  - platform: indevolt_modbus
    charge_power:
      id: battery_charge_output
    discharge_power:
      id: battery_discharge_output
```

| Hub option | Default | Description |
|---|---|---|
| `auto_realtime_control` | `false` | Select the `Real-time control` mode (1144 = 4) before a power command |
| `max_charge_power` | `800` | Power (W) of `charge_power` at 1.0, up to 10800 |
| `max_discharge_power` | `800` | Same for `discharge_power` |
| `charge_end_soc` | `100` | End SOC (%) written to 1152 with a charge command |
| `discharge_end_soc` | `10` | End SOC (%) written to 1152 with a discharge command |

The request is `discharge - charge`: end SOC (1152), power (1151), then the order (1150: standby, charge, discharge).

- Only the values that change are written, **one register at a time**, each one after the previous frame has left:
  the queue does not grow, the latest value wins.
- The battery wants at least 1 s between two requests, so a change takes effect after one to a few seconds. Do not
  feed a regulator faster than that (`throttle: 3s` on the meter).
- Nothing is written before the first non zero request.
- While a request is running with `auto_realtime_control: true`, a mode changed from the INDEVOLT app is taken back:
  stop the regulator (or select the mode from ESPHome) first.
- Selecting another `system_mode` (`Self-consumption`) gives the battery back: a running request is first stopped.
- The outputs have **not been tested on a battery**.

Complete example: [`test_dualpidplug_indevolt_modbus.yaml`](../dualpidplug/test_dualpidplug_indevolt_modbus.yaml).

## Limits and warnings

- **Untested on hardware** by the author: the register table is taken from the documentation only. Start read-only
  (no `number` / `select` / `switch`) and compare the values with the INDEVOLT app before any write.
- The serial-number registers (`*_sn`) are read as 8 registers (16 characters): the documentation gives
  the start address and "string" but not the length.
- The fault bits (`fault`, `fault_active`) use the bit numbers of the documentation as bit indexes (bit 0 = least
  significant): if the table counts from 1, every label is shifted by one.
- The grid code (`grid_standard`) is read only here, and the cluster (parallel) settings are left out.
- The firmware versions are decoded as documented (`14501` = V1.45.01, `108` = V1.08, `15` = V1.5).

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
