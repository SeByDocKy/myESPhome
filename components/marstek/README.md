# marstek

Native ESPHome component for **Marstek Venus** home batteries, read and controlled over **Modbus**: either
**Modbus RTU** on the RS485 port of the battery, or **Modbus TCP** over your LAN (WiFi ESP32 to the Ethernet port of
the battery, or to an RS485 / Modbus TCP gateway).

One component for both transports. It sits on top of ESPHome's own `modbus` bus and `modbus_controller`, which poll the
battery; `marstek` only adds the entities, the per-model register maps and the RS485 control mode. What changes between
RTU and TCP is the transport declared under the `modbus:` bus, not the `marstek:` block.

The register maps are the ones of the Home Assistant integration
[ViperRNMC/marstek_venus_modbus](https://github.com/ViperRNMC/marstek_venus_modbus).

The set of available entities depends on the battery **model** chosen in the hub: every platform only accepts the
keys that model has, and `esphome config` tells you when you ask for one it does not.

Requires **ESPHome 2026.11.0** or later (`modbus_controller` with `SensorItem` / `WriterEntity`). Modbus TCP also needs
the serial-over-TCP components of the ESPHome pull requests
[#20061](https://github.com/esphome/esphome/pull/20061) (`modbus_tcp_uart`) and
[#20198](https://github.com/esphome/esphome/pull/20198) (`tcp_uart` / `uart`), not merged yet: the syntax below is the
one announced for them.

## Supported models

| `model:` | Battery | Modbus TCP connection | Modbus RTU | Register map status (per the HA integration) |
|---|---|---|---|---|
| `a` | Venus A | Ethernet (RJ45) port of the battery | RS485 port | untested |
| `d` | Venus D | Ethernet (RJ45) port of the battery | RS485 port | untested |
| `e_v3` | Venus E v3 | Ethernet (RJ45) port of the battery | RS485 port | partially validated on hardware |
| `e_v12` | Venus E v1/v2 | no Ethernet port: needs an RS485 to Modbus TCP gateway (Elfin EW11, PUSR DR134, Waveshare...) | RS485 port | no reservation stated upstream |

Entities are **opt-in**: nothing is created unless you list it. The RTU register maps are assumed identical to the TCP
ones (same registers, same function codes).

## Installation

```yaml
external_components:
  - source: github://SeByDocKy/myESPhome
    components: [marstek]
    refresh: 10s
```

`modbus` and `modbus_controller` are ESPHome built-ins; `marstek` auto-loads `modbus_controller`.

## Configuration

The hub points to a `modbus_controller` (the address of the battery, the poll period, the retries) and, optionally,
to a second one with a slower `update_interval` that polls the slow-changing entities (energy totals, versions,
schedules...), the same 10 s / 60 s split as the HA integration.

### Modbus RTU (RS485)

The ESP32 talks to the RS485 port of the battery through an RS485 <-> TTL converter. Baud rate and parity as set on the
battery (a third-party guide reports 9600 8N1 by default, 8E1 on some firmware: check yours; swap A and B if nothing
answers).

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
    send_wait_time: 100ms
    turnaround_time: 100ms
```

### Modbus TCP

Real Modbus TCP (MBAP header) goes through `tcp_uart` (the socket seen as a UART) and `modbus_tcp_uart` (RTU <-> MBAP
translation in front of the `modbus` bus). The raw `tcp_uart` alone would tunnel RTU frames, which a Modbus TCP server
does not understand.

```yaml
external_components:
  - source: github://pr#20061
    components: [modbus_tcp_uart]
    refresh: 10s
  - source: github://pr#20198
    components: [ble_nus, tcp_uart, uart, usb_cdc_acm, usb_uart]
    refresh: 10s

tcp_uart:
  - id: modbus_0_link
    host: 192.168.1.60        # IP address given to the battery by your router
    port: 502

modbus_tcp_uart:
  - id: modbus_0_uart
    tcp_uart_id: modbus_0_link

modbus:
  - id: modbus_0
    uart_id: modbus_0_uart
    send_wait_time: 100ms
    turnaround_time: 100ms
```

These blocks are what pvbrain2's [`device_modbus_tcp.yaml`](https://github.com/SeByDocKy/pvbrain2) package declares.

### The battery

```yaml
modbus_controller:
  - id: venus_fast_modbus_controller
    address: 1                # Modbus unit id
    modbus_id: modbus_0
    update_interval: 10s
  - id: venus_slow_modbus_controller   # optional
    address: 1
    modbus_id: modbus_0
    update_interval: 60s

marstek:
  id: venus
  model: e_v3                 # a | d | e_v12 | e_v3
  modbus_controller_id: venus_fast_modbus_controller
  slow_modbus_controller_id: venus_slow_modbus_controller
  auto_rs485_control: false

sensor:
  - platform: marstek
    marstek_id: venus
    battery:
      soc:
        name: ${name}_battery_soc
    battery_power:
      name: ${name}_battery_power
    stored_energy:            # calculated: reads its own sources, nothing else to declare
      name: ${name}_stored_energy

select:
  - platform: marstek
    marstek_id: venus
    user_work_mode:
      name: ${name}_user_work_mode
```

Ready-made packages with **every** entity of a model are in `code/` (`device_marstek_<model>.yaml`, generated by
`tools/gen_yaml.py`), with a test YAML per model and transport (`test_marstek_<model>_tcp.yaml`,
`test_marstek_<model>_rtu.yaml`). Keep the entities you need.

### Hub options

| Option | Default | Description |
|---|---|---|
| `model` | required | Register map: `a`, `d`, `e_v12`, `e_v3`. |
| `modbus_controller_id` | required | The `modbus_controller` that polls the battery (address, `update_interval`, retries). |
| `slow_modbus_controller_id` | none | A second `modbus_controller` of the same battery with a slower `update_interval`: it polls the slow entities. Without it, everything is polled by the main controller. |
| `auto_rs485_control` | `false` | Enable the RS485 control mode automatically before writing a command register (see below). |

The poll period, the retries and the offline detection are the ones of `modbus_controller`; the bus timing
(`send_wait_time`, `turnaround_time`) is the one of `modbus`.

## Entities

Number of entities per model:

| Model | sensor | text_sensor | binary_sensor | number | switch | select | button | Total |
|---|---|---|---|---|---|---|---|---|
| A | 134 | 5 | 3 | 29 | 8 | 2 | 1 | 182 |
| D | 120 | 7 | 5 | 29 | 8 | 2 | 1 | 172 |
| E v1/v2 | 36 | 8 | 6 | 31 | 8 | 3 | 1 | 93 |
| E v3 | 53 | 7 | 3 | 29 | 8 | 2 | 1 | 103 |

Every platform block takes `marstek_id:` and any of the keys below. The columns give the register of the key on each
model (`–` = not available on that model, `calc` = calculated by the component).

### sensor

The `sensor` platform groups the per-channel/per-pack entities under `dc_channels:` (indexed `pv0`..`pv3`), `ac:`, and `battery:` (with `battery.packs.pack0`..`pack5`, each holding `soc:` and an ordered `cells:` list). Every other platform stays flat.

| Key | A | D | E v1/v2 | E v3 |
|---|---|---|---|---|
| `dc_channels.pv0.voltage` | 30020 | 30020 | – | – |
| `dc_channels.pv0.current` | 30024 | 30024 | – | – |
| `dc_channels.pv0.power` | 30037 | 30037 | – | – |
| `dc_channels.pv1.voltage` | 30021 | 30021 | – | – |
| `dc_channels.pv1.current` | 30025 | 30025 | – | – |
| `dc_channels.pv1.power` | 30038 | 30038 | – | – |
| `dc_channels.pv2.voltage` | 30022 | 30022 | – | – |
| `dc_channels.pv2.current` | 30026 | 30026 | – | – |
| `dc_channels.pv2.power` | 30039 | 30039 | – | – |
| `dc_channels.pv3.voltage` | 30023 | 30023 | – | – |
| `dc_channels.pv3.current` | 30027 | 30027 | – | – |
| `dc_channels.pv3.power` | 30040 | 30040 | – | – |
| `ac.voltage` | 32200 | 32200 | 32200 | 32200 |
| `ac.current` | 37004 | 37004 | 32201 | 37004 |
| `ac.frequency` | 32204 | 32204 | 32204 | 32204 |
| `ac.power` | 30006 | 30006 | 32202 | 30006 |
| `ac.offgrid_voltage` | 32300 | 32300 | 32300 | 32300 |
| `ac.offgrid_current` | 32301 | 32301 | 32301 | 32301 |
| `ac.offgrid_power` | 32302 | 32302 | 32302 | 32302 |
| `battery.voltage` | 30100 | 30100 | 32100 | 30100 |
| `battery.current` | 30101 | 30101 | 32101 | 30101 |
| `battery.soc` | 32104 | 32104 | 32104 | 34002 |
| `battery.total_energy` | 32105 | 32105 | 32105 | 32105 |
| `battery.cycle_count` | 34003 | 34003 | – | 34003 |
| `battery.cycle_count_calc` | calc | calc | calc | calc |
| `battery.packs.pack0.soc` | 34002 | 34002 | – | 34002 |
| `battery.packs.pack0.cells[0]` | 34018 | 34018 | – | 34018 |
| `battery.packs.pack0.cells[1]` | 34019 | 34019 | – | 34019 |
| `battery.packs.pack0.cells[2]` | 34020 | 34020 | – | 34020 |
| `battery.packs.pack0.cells[3]` | 34021 | 34021 | – | 34021 |
| `battery.packs.pack0.cells[4]` | 34022 | 34022 | – | 34022 |
| `battery.packs.pack0.cells[5]` | 34023 | 34023 | – | 34023 |
| `battery.packs.pack0.cells[6]` | 34024 | 34024 | – | 34024 |
| `battery.packs.pack0.cells[7]` | 34025 | 34025 | – | 34025 |
| `battery.packs.pack0.cells[8]` | 34026 | 34026 | – | 34026 |
| `battery.packs.pack0.cells[9]` | 34027 | 34027 | – | 34027 |
| `battery.packs.pack0.cells[10]` | 34028 | 34028 | – | 34028 |
| `battery.packs.pack0.cells[11]` | 34029 | 34029 | – | 34029 |
| `battery.packs.pack0.cells[12]` | 34030 | 34030 | – | 34030 |
| `battery.packs.pack0.cells[13]` | – | 34031 | – | 34031 |
| `battery.packs.pack0.cells[14]` | – | 34032 | – | 34032 |
| `battery.packs.pack0.cells[15]` | – | 34033 | – | 34033 |
| `battery.packs.pack1.soc` | 34102 | 34102 | – | – |
| `battery.packs.pack1.cells[0]` | 34118 | 34118 | – | – |
| `battery.packs.pack1.cells[1]` | 34119 | 34119 | – | – |
| `battery.packs.pack1.cells[2]` | 34120 | 34120 | – | – |
| `battery.packs.pack1.cells[3]` | 34121 | 34121 | – | – |
| `battery.packs.pack1.cells[4]` | 34122 | 34122 | – | – |
| `battery.packs.pack1.cells[5]` | 34123 | 34123 | – | – |
| `battery.packs.pack1.cells[6]` | 34124 | 34124 | – | – |
| `battery.packs.pack1.cells[7]` | 34125 | 34125 | – | – |
| `battery.packs.pack1.cells[8]` | 34126 | 34126 | – | – |
| `battery.packs.pack1.cells[9]` | 34127 | 34127 | – | – |
| `battery.packs.pack1.cells[10]` | 34128 | 34128 | – | – |
| `battery.packs.pack1.cells[11]` | 34129 | 34129 | – | – |
| `battery.packs.pack1.cells[12]` | 34130 | 34130 | – | – |
| `battery.packs.pack1.cells[13]` | – | 34131 | – | – |
| `battery.packs.pack1.cells[14]` | – | 34132 | – | – |
| `battery.packs.pack1.cells[15]` | – | 34133 | – | – |
| `battery.packs.pack2.soc` | 34202 | 34202 | – | – |
| `battery.packs.pack2.cells[0]` | 34218 | 34218 | – | – |
| `battery.packs.pack2.cells[1]` | 34219 | 34219 | – | – |
| `battery.packs.pack2.cells[2]` | 34220 | 34220 | – | – |
| `battery.packs.pack2.cells[3]` | 34221 | 34221 | – | – |
| `battery.packs.pack2.cells[4]` | 34222 | 34222 | – | – |
| `battery.packs.pack2.cells[5]` | 34223 | 34223 | – | – |
| `battery.packs.pack2.cells[6]` | 34224 | 34224 | – | – |
| `battery.packs.pack2.cells[7]` | 34225 | 34225 | – | – |
| `battery.packs.pack2.cells[8]` | 34226 | 34226 | – | – |
| `battery.packs.pack2.cells[9]` | 34227 | 34227 | – | – |
| `battery.packs.pack2.cells[10]` | 34228 | 34228 | – | – |
| `battery.packs.pack2.cells[11]` | 34229 | 34229 | – | – |
| `battery.packs.pack2.cells[12]` | 34230 | 34230 | – | – |
| `battery.packs.pack2.cells[13]` | – | 34231 | – | – |
| `battery.packs.pack2.cells[14]` | – | 34232 | – | – |
| `battery.packs.pack2.cells[15]` | – | 34233 | – | – |
| `battery.packs.pack3.soc` | 34302 | 34302 | – | – |
| `battery.packs.pack3.cells[0]` | 34318 | 34318 | – | – |
| `battery.packs.pack3.cells[1]` | 34319 | 34319 | – | – |
| `battery.packs.pack3.cells[2]` | 34320 | 34320 | – | – |
| `battery.packs.pack3.cells[3]` | 34321 | 34321 | – | – |
| `battery.packs.pack3.cells[4]` | 34322 | 34322 | – | – |
| `battery.packs.pack3.cells[5]` | 34323 | 34323 | – | – |
| `battery.packs.pack3.cells[6]` | 34324 | 34324 | – | – |
| `battery.packs.pack3.cells[7]` | 34325 | 34325 | – | – |
| `battery.packs.pack3.cells[8]` | 34326 | 34326 | – | – |
| `battery.packs.pack3.cells[9]` | 34327 | 34327 | – | – |
| `battery.packs.pack3.cells[10]` | 34328 | 34328 | – | – |
| `battery.packs.pack3.cells[11]` | 34329 | 34329 | – | – |
| `battery.packs.pack3.cells[12]` | 34330 | 34330 | – | – |
| `battery.packs.pack3.cells[13]` | – | 34331 | – | – |
| `battery.packs.pack3.cells[14]` | – | 34332 | – | – |
| `battery.packs.pack3.cells[15]` | – | 34333 | – | – |
| `battery.packs.pack4.soc` | 34402 | 34402 | – | – |
| `battery.packs.pack4.cells[0]` | 34418 | – | – | – |
| `battery.packs.pack4.cells[1]` | 34419 | – | – | – |
| `battery.packs.pack4.cells[2]` | 34420 | – | – | – |
| `battery.packs.pack4.cells[3]` | 34421 | – | – | – |
| `battery.packs.pack4.cells[4]` | 34422 | – | – | – |
| `battery.packs.pack4.cells[5]` | 34423 | – | – | – |
| `battery.packs.pack4.cells[6]` | 34424 | – | – | – |
| `battery.packs.pack4.cells[7]` | 34425 | – | – | – |
| `battery.packs.pack4.cells[8]` | 34426 | – | – | – |
| `battery.packs.pack4.cells[9]` | 34427 | – | – | – |
| `battery.packs.pack4.cells[10]` | 34428 | – | – | – |
| `battery.packs.pack4.cells[11]` | 34429 | – | – | – |
| `battery.packs.pack4.cells[12]` | 34430 | – | – | – |
| `battery.packs.pack5.soc` | 34502 | 34502 | – | – |
| `battery.packs.pack5.cells[0]` | 34518 | – | – | – |
| `battery.packs.pack5.cells[1]` | 34519 | – | – | – |
| `battery.packs.pack5.cells[2]` | 34520 | – | – | – |
| `battery.packs.pack5.cells[3]` | 34521 | – | – | – |
| `battery.packs.pack5.cells[4]` | 34522 | – | – | – |
| `battery.packs.pack5.cells[5]` | 34523 | – | – | – |
| `battery.packs.pack5.cells[6]` | 34524 | – | – | – |
| `battery.packs.pack5.cells[7]` | 34525 | – | – | – |
| `battery.packs.pack5.cells[8]` | 34526 | – | – | – |
| `battery.packs.pack5.cells[9]` | 34527 | – | – | – |
| `battery.packs.pack5.cells[10]` | 34528 | – | – | – |
| `battery.packs.pack5.cells[11]` | 34529 | – | – | – |
| `battery.packs.pack5.cells[12]` | 34530 | – | – | – |
| `battery_power` | 30001 | 30001 | 32102 | 30001 |
| `bluetooth_status` | 30301 | 30301 | 30301 | 30301 |
| `bms_version` | 30204 | 30204 | 31102 | 30204 |
| `conversion_efficiency` | calc | calc | calc | calc |
| `ems_version` | 30200 | 30200 | 31101 | 30200 |
| `internal_mos1_temperature` | 35001 | 35001 | 35001 | 35001 |
| `internal_mos2_temperature` | 35002 | 35002 | 35002 | 35002 |
| `internal_temperature` | 35000 | 35000 | 35000 | 35000 |
| `max_cell_temperature` | 35010 | 35010 | 35010 | 35010 |
| `max_cell_voltage` | 37007 | 37007 | 37007 | 37007 |
| `min_cell_temperature` | 35011 | 35011 | 35011 | 35011 |
| `min_cell_voltage` | 37008 | 37008 | 37008 | 37008 |
| `modbus_address` | 41100 | 41100 | 41100 | 41100 |
| `round_trip_efficiency_monthly` | calc | calc | calc | calc |
| `round_trip_efficiency_total` | calc | calc | calc | calc |
| `software_version` | – | – | 31100 | – |
| `solar_power_total` | calc | calc | – | – |
| `stored_energy` | calc | calc | calc | calc |
| `total_charging_energy` | 33000 | 33000 | 33000 | 33000 |
| `total_daily_charging_energy` | 33004 | 33004 | 33004 | 33004 |
| `total_daily_discharging_energy` | 33006 | 33006 | 33006 | 33006 |
| `total_discharging_energy` | 33002 | 33002 | 33002 | 33002 |
| `total_monthly_charging_energy` | 33008 | 33008 | 33008 | 33008 |
| `total_monthly_discharging_energy` | 33010 | 33010 | 33010 | 33010 |
| `vms_version` | 30202 | 30202 | – | 30202 |
| `wifi_signal_strength` | 30303 | 30303 | 30303 | 30303 |

### text_sensor

| Key | A | D | E v1/v2 | E v3 |
|---|---|---|---|---|
| `ble_mac_address` | 30304 | 30304 | 30402 | 30304 |
| `comm_module_firmware` | 30350 | 30350 | 30800 | 30350 |
| `device_name` | 31000 | 31000 | 31000 | 31000 |
| `inverter_state` | 35100 | 35100 | 35100 | 35100 |
| `firmware_version` | calc | calc | calc | calc |
| `alarm_status` | – | 36000 | 36000 | – |
| `fault_status` | – | 36100 | 36100 | – |
| `sn_code` | – | – | 31200 | – |
| `device_ip` | – | – | – | 30400 |
| `gateway_ip` | – | – | – | 30402 |

- `fault_status` / `alarm_status` list the active bits by name, or `OK`. Bit names are only known for the E v1/v2
  (and bit 4 of the D fault register); unknown bits are shown as `Bit <n>`.
- `firmware_version` is built as in the HA integration: `V<ems>.<bms>` (E v1/v2) or `V<ems>.<vms>.<bms>`.
- `ble_mac_address` is decoded from 12 ASCII hex characters into `AA:BB:CC:DD:EE:FF`.

### binary_sensor

| Key | A | D | E v1/v2 | E v3 |
|---|---|---|---|---|
| `wifi_status` | 30300 | 30300 | 30300 | 30300 |
| `cloud_status` | 30302 | 30302 | 30302 | 30302 |
| `modbus_connection` | calc | calc | calc | calc |
| `alarm_active` | – | 36000 | 36000 | – |
| `fault_active` | – | 36100 | 36100 | – |
| `discharge_limit_mode` | – | – | 41010 | – |

- `fault_active` / `alarm_active` are ON when any bit of the corresponding status register is set.
- `modbus_connection` has no register: ON while the battery answers, OFF once it is declared offline.

### number

| Key | A | D | E v1/v2 | E v3 |
|---|---|---|---|---|
| `charge_to_soc` | 42011 | 42011 | 42011 | 42011 |
| `set_charge_power` | 42020 | 42020 | 42020 | 42020 |
| `set_discharge_power` | 42021 | 42021 | 42021 | 42021 |
| `schedule_1_days` | 43100 | 43100 | 43100 | 43100 |
| `schedule_1_start` | 43101 | 43101 | 43101 | 43101 |
| `schedule_1_end` | 43102 | 43102 | 43102 | 43102 |
| `schedule_1_mode` | 43103 | 43103 | 43103 | 43103 |
| `schedule_2_days` | 43105 | 43105 | 43105 | 43105 |
| `schedule_2_start` | 43106 | 43106 | 43106 | 43106 |
| `schedule_2_end` | 43107 | 43107 | 43107 | 43107 |
| `schedule_2_mode` | 43108 | 43108 | 43108 | 43108 |
| `schedule_3_days` | 43110 | 43110 | 43110 | 43110 |
| `schedule_3_start` | 43111 | 43111 | 43111 | 43111 |
| `schedule_3_end` | 43112 | 43112 | 43112 | 43112 |
| `schedule_3_mode` | 43113 | 43113 | 43113 | 43113 |
| `schedule_4_days` | 43115 | 43115 | 43115 | 43115 |
| `schedule_4_start` | 43116 | 43116 | 43116 | 43116 |
| `schedule_4_end` | 43117 | 43117 | 43117 | 43117 |
| `schedule_4_mode` | 43118 | 43118 | 43118 | 43118 |
| `schedule_5_days` | 43120 | 43120 | 43120 | 43120 |
| `schedule_5_start` | 43121 | 43121 | 43121 | 43121 |
| `schedule_5_end` | 43122 | 43122 | 43122 | 43122 |
| `schedule_5_mode` | 43123 | 43123 | 43123 | 43123 |
| `schedule_6_days` | 43125 | 43125 | 43125 | 43125 |
| `schedule_6_start` | 43126 | 43126 | 43126 | 43126 |
| `schedule_6_end` | 43127 | 43127 | 43127 | 43127 |
| `schedule_6_mode` | 43128 | 43128 | 43128 | 43128 |
| `max_charge_power` | 44002 | 44002 | 44002 | 44002 |
| `max_discharge_power` | 44003 | 44003 | 44003 | 44003 |
| `charging_cutoff_capacity` | – | – | 44000 | – |
| `discharging_cutoff_capacity` | – | – | 44001 | – |

- The value is `register x scale` (`charging_cutoff_capacity` and `discharging_cutoff_capacity` are in %, the
  register holds tenths of a percent).
- `schedule_<n>_start` / `_end` are `HHMM` values (830 = 08:30), not minutes.
- `schedule_<n>_mode`: `-1` self-consumption, negative = charge power in W, positive = discharge power in W.
- `schedule_<n>_days` is a **bit mask** (0-127): Monday = 1, Tuesday = 2, Wednesday = 4, Thursday = 8, Friday = 16,
  Saturday = 32, Sunday = 64. Weekdays only = 31, weekend = 96, every day = 127. (The HA integration exposes it as a
  single-day select; a number allows any combination.)
- Power limits are capped at 1500 W on the Venus A and 2500 W on the others.

### switch

| Key | A | D | E v1/v2 | E v3 |
|---|---|---|---|---|
| `backup_function` | 41200 | 41200 | 41200 | 41200 |
| `rs485_control_mode` | 42000 | 42000 | 42000 | 42000 |
| `schedule_1_enabled` | 43104 | 43104 | 43104 | 43104 |
| `schedule_2_enabled` | 43109 | 43109 | 43109 | 43109 |
| `schedule_3_enabled` | 43114 | 43114 | 43114 | 43114 |
| `schedule_4_enabled` | 43119 | 43119 | 43119 | 43119 |
| `schedule_5_enabled` | 43124 | 43124 | 43124 | 43124 |
| `schedule_6_enabled` | 43129 | 43129 | 43129 | 43129 |

- A switch is ON when its register equals its "on" value. `backup_function` is inverted on the battery (0 = on).
- `rs485_control_mode` writes `21930` (on) / `21947` (off) to register 42000.
- Nothing is written at boot: the state always comes from the battery.

### select

| Key | A | D | E v1/v2 | E v3 |
|---|---|---|---|---|
| `force_mode` | 42010 | 42010 | 42010 | 42010 |
| `user_work_mode` | 43000 | 43000 | 43000 | 43000 |
| `grid_standard` | – | – | 44100 | – |

- `user_work_mode`: `manual` (0), `anti_feed` (1), `trade_mode` (2).
- `force_mode`: `standby` (0), `charge` (1), `discharge` (2).
- `grid_standard` (E v1/v2): Auto, EN50549, Netherlands, Germany, Austria, United Kingdom, Spain, Poland, Italy, China.

### button

| Key | A | D | E v1/v2 | E v3 |
|---|---|---|---|---|
| `reset_device` | 41000 | 41000 | 41000 | 41000 |

`factory_reset` of the HA integration is deliberately **not** provided: its YAML sends the same value as
`reset_device`, which looks like a copy/paste error. `reset_device` uses the value of the HA integration, not
verified independently.

## Reading: polling and ranges

- Entities are grouped into **read ranges** by the `modbus_controller`: neighbouring registers are fetched in one
  request. The entities flagged slow in the tables above are polled by the slow controller when there is one.
  Declare fewer entities and you get fewer requests.
- The battery answers one request at a time: if the cycles overlap, the controller logs a duplicate / busy warning.
  Raise `update_interval`, or declare fewer entities (a Venus A with all its cell voltages needs many requests).
- The hub reads the battery SOC register (32104) by itself when the `modbus_connection` binary sensor is declared, so
  that the sensor goes ON at the very first reply (the controller only reports offline -> online transitions).
- A Modbus exception reply (for instance a register the model does not implement) does not stall the queue.

## Writing and the RS485 control mode

The command registers (42010 force mode, 42011 charge to SOC, 42020 / 42021 charge and discharge power...) only work
when the battery is in **RS485 control mode**: write `21930` to register 42000 (the `rs485_control_mode` switch).
With `auto_rs485_control: true` the component does it for you, once, before the first write to a command register.

Take care: in this mode the battery follows your commands, not its own logic. Writes are queued in order behind the
polling requests of the current cycle, as single-register writes (function code 06). A value written is shown right
away and the values read back are ignored for a few seconds, so that the entity does not jump back while the battery
applies the command.

## Multiple batteries

One `modbus_controller` (and its `modbus` bus) per battery address, and one `marstek` hub per battery.

## Differences from the HA integration and open points

- `schedule_<n>_days` is a number (bit mask) instead of a single-day select.
- `factory_reset` is not provided: its YAML sends the same value as `reset_device`, which looks like a copy/paste
  error. `reset_device` uses the value of the HA integration, not verified independently.
- `device_ip` / `gateway_ip` (E v3) are shown as `a.b.c.d` from the 4 bytes in register order. The HA integration
  itself has no decoder for that type, so this layout is **not confirmed**.
- `ac_offgrid_current` on the E v3: the HA notes say register 32301 returns the voltage there; treat it as unreliable.
- The Venus A and D register maps are marked "untested" upstream, the E v3 "partially validated".
- Venus A / D with a PV input: the charge / discharge energy totals may include energy that goes to the house loads
  (see the HA integration notes), so do not feed them to the Energy dashboard without checking.
- Modbus RTU is not validated: the RTU register map is assumed identical to the TCP one.

## Testing status

Done, with ESPHome 2026.11.1:

- `esphome config` on the four models with **every** entity of each model, over Modbus TCP (the pull requests
  #20061 / #20198 fetched from GitHub) and over Modbus RTU, and rejection of the keys a model does not have.
- C++ generation, then a native build on the ESPHome `host` platform of the four models over Modbus RTU, without
  warning, and a start of the resulting program (configuration dump, no crash).

**Not done:** no build of the Modbus TCP variant (the code of the pull requests does not compile yet against ESPHome
2026.11.1: `uart_virtual.h` uses a `StaticRingBuffer::pop()` of the development branch), no ESP32 firmware build, and no
test on a real battery, over RTU or TCP.

## Regenerating

`registers.py` is generated from the register YAML files of the HA integration:

```bash
python tools/gen_registers.py <path>/custom_components/marstek_modbus/registers <source-commit>
```

`tools/gen_yaml.py` regenerates the packages and tests of `code/` from `registers.py`.

The register definitions are Copyright (c) 2025 Viper, MIT License
([ViperRNMC/marstek_venus_modbus](https://github.com/ViperRNMC/marstek_venus_modbus)).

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
