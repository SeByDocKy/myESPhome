#!/usr/bin/env python3
"""Generate the example packages and tests of the marstek component from registers.py.

Writes, in ../../../code/:
  device_marstek_<model>.yaml        every entity of a model (modbus_controller x2 + marstek hub + the 7 platforms)
  device_marstek.yaml                the entities every model has, the model is a package var (+ ../test_marstek.yaml)
  test_marstek_<model>_tcp.yaml      the package over Modbus TCP (tcp_uart + modbus_tcp_uart, pvbrain2 package)
  test_marstek_<model>_rtu.yaml      the package over Modbus RTU (UART wired to the RS485 port of the battery)

Usage:  python gen_yaml.py
Entity names are written unquoted as `name: ${name}_${marstek_name}_<key>` (the author's convention).
The nested sensor: layout (dc_channels / ac / battery.packs) mirrors components/marstek/sensor/__init__.py.
"""
import importlib.util
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("registers", HERE.parent / "registers.py")
registers = importlib.util.module_from_spec(spec)
spec.loader.exec_module(registers)

OUT = HERE.parent.parent.parent / "code"

MAX_PV_CHANNELS = 4
PV_FIELDS = ("voltage", "current", "power")
MAX_BATTERY_PACKS = 6
MAX_CELLS_PER_PACK = 16

AC_FIELDS = {
    "voltage": "ac_voltage",
    "current": "ac_current",
    "frequency": "ac_frequency",
    "power": "ac_power",
    "offgrid_voltage": "ac_offgrid_voltage",
    "offgrid_current": "ac_offgrid_current",
    "offgrid_power": "ac_offgrid_power",
}
BATTERY_FIELDS = {
    "voltage": "battery_voltage",
    "current": "battery_current",
    "soc": "battery_soc",
    "total_energy": "battery_total_energy",
    "cycle_count": "battery_cycle_count",
    "cycle_count_calc": "battery_cycle_count_calc",
}

NAME = "${name}_${marstek_name}"

ENERGY_HEAD = """\
globals:
  - id: ${marstek_name}_energy_yesterday_global
    type: float
    restore_value: yes

time:
  - platform: sntp
    id: !extend my_time
    on_time:
      - seconds: ${my_second}
        minutes: ${my_minute}
        hours: ${my_hours}
        then:
          - globals.set:
              id: ${marstek_name}_energy_yesterday_global
              value: !lambda return ( id(${marstek_name}_energy_yesterday_global) =  float( id(${marstek_name}_energy_today).state) );
"""

ENERGY_SENSORS = """\

  - platform: total_daily_energy
    name: ${name}_${marstek_name}_energy_today
    id: ${marstek_name}_energy_today
    power_id: ${marstek_name}_ac_power
    unit_of_measurement: 'kWh'
    accuracy_decimals: 1
    method: right
    restore: true
    filters:
        # Multiplication factor from W to kW is 0.001
      - multiply: 0.001
    icon: mdi:counter

  - platform: template
    name: ${name}_${marstek_name}_energy_yesterday
    id: ${marstek_name}_energy_yesterday
    unit_of_measurement: 'kWh'
    accuracy_decimals: 1
    icon: mdi:counter
    lambda: |-
      return (id(${marstek_name}_energy_yesterday).state = id(${marstek_name}_energy_yesterday_global));
"""


def pv_key(i, field):
    return f"mppt{i + 1}_{field}"


def pack_soc_key(i):
    return f"battery_soc_{i + 1}"


def cell_key(i, c):
    return f"battery_{i + 1}_cell_{c + 1}_voltage"


def comment(s):
    if s.get("kind") == "calc":
        return "calculated"
    if "register" not in s:
        return "no register: reported by the hub" if s.get("kind") == "connection" else ""
    if "command" in s:
        return f"reg {s['register']} <- {s['command']}"
    count = s.get("count", 1)
    return f"reg {s['register']}" + (f" x{count}" if count > 1 else "")


def leaf(lines, indent, key, s, label):
    pad = " " * indent
    note = comment(s)
    lines.append(f"{pad}{key}:" + (f"{' ' * max(1, 22 - len(key) - indent)}# {note}" if note else ""))
    lines.append(f"{pad}  name: {NAME}_{label}")


def sensor_block(specs):
    lines = ["sensor:", "  - platform: marstek", "    marstek_id: ${marstek_id}"]

    pv_indices = [i for i in range(MAX_PV_CHANNELS) if any(pv_key(i, f) in specs for f in PV_FIELDS)]
    if pv_indices:
        lines.append("    dc_channels:")
        for i in pv_indices:
            lines.append(f"      pv{i}:")
            for field in PV_FIELDS:
                if pv_key(i, field) in specs:
                    leaf(lines, 8, field, specs[pv_key(i, field)], f"pv{i}_{field}")

    if any(flat in specs for flat in AC_FIELDS.values()):
        lines.append("    ac:")
        for field, flat in AC_FIELDS.items():
            if flat in specs:
                leaf(lines, 6, field, specs[flat], f"ac_{field}")
                if field == "power":  # integrated by the energy_today sensor below
                    lines.append("        id: ${marstek_name}_ac_power")

    pack_indices = [
        i for i in range(MAX_BATTERY_PACKS) if any(cell_key(i, c) in specs for c in range(MAX_CELLS_PER_PACK))
    ]
    if any(flat in specs for flat in BATTERY_FIELDS.values()) or pack_indices:
        lines.append("    battery:")
        for field, flat in BATTERY_FIELDS.items():
            if flat in specs:
                leaf(lines, 6, field, specs[flat], f"battery_{field}")
        if pack_indices:
            lines.append("      packs:")
            for i in pack_indices:
                lines.append(f"        pack{i}:")
                if pack_soc_key(i) in specs:
                    leaf(lines, 10, "soc", specs[pack_soc_key(i)], f"pack{i}_soc")
                elif i == 0 and "battery_soc" in specs:
                    lines.append(f"          soc:                  # same register as battery.soc (reg {specs['battery_soc']['register']})")
                    lines.append(f"            name: {NAME}_pack{i}_soc")
                cells = [c for c in range(MAX_CELLS_PER_PACK) if cell_key(i, c) in specs]
                if cells:
                    lines.append("          cells:")
                    for c in cells:
                        lines.append(f"            - name: {NAME}_pack{i}_cell{c}_voltage  # {comment(specs[cell_key(i, c)])}")

    grouped = set(AC_FIELDS.values()) | set(BATTERY_FIELDS.values())
    grouped |= {pv_key(i, f) for i in range(MAX_PV_CHANNELS) for f in PV_FIELDS}
    grouped |= {pack_soc_key(i) for i in range(MAX_BATTERY_PACKS)}
    grouped |= {cell_key(i, c) for i in range(MAX_BATTERY_PACKS) for c in range(MAX_CELLS_PER_PACK)}
    for key in sorted(k for k in specs if k not in grouped):
        leaf(lines, 4, key, specs[key], key)
    return lines


def flat_block(platform, specs, extra=()):
    lines = [f"{platform}:", "  - platform: marstek", "    marstek_id: ${marstek_id}"]
    for key, s in specs.items():
        leaf(lines, 4, key, s, key)
    lines += list(extra)
    return lines


def common_data():
    """The entities every model has (same key on a, d, e_v12 and e_v3): usable whatever `marstek_model` is."""
    models = list(registers.REGISTERS.values())
    return {
        platform: {k: s for k, s in models[0][platform].items() if all(k in m[platform] for m in models)}
        for platform in models[0]
    }


def package(model, data):
    generic = model is None
    if generic:
        header = [
            "# Marstek Venus (any model): the entities that every model has (GENERATED by",
            "# components/marstek/tools/gen_yaml.py). The entities of one model only (PV inputs, cell voltages, packs...) are",
            "# rejected by `esphome config` on the other models: add them in your own YAML, see device_marstek_<model>.yaml.",
            "# Keep the entities you need: the battery answers one request at a time, so every entity declared is one more",
            "# register to poll.",
            "# Package vars: marstek_name, marstek_id, marstek_model (a, d, e_v12 or e_v3), marstek_modbus_controller (id of the",
            "# modbus bus), marstek_modbus_address, marstek_fast_update_interval, marstek_slow_update_interval,",
            "# marstek_auto_rs485_control (optional, default false: 'true' to drive the battery, e.g. with the outputs).",
            "",
        ]
        model_line = "  model: ${marstek_model}"
    else:
        header = [
            f"# Marstek {registers.MODEL_NAMES[model]}: every entity of the `{model}` register map ({registers.MODEL_NOTES[model]}).",
            "# GENERATED by components/marstek/tools/gen_yaml.py. Keep the entities you need: the battery answers one",
            "# request at a time, so every entity declared is one more register to poll.",
            "# Package vars: marstek_name, marstek_id, marstek_modbus_controller (id of the modbus bus), marstek_modbus_address,",
            "# marstek_fast_update_interval, marstek_slow_update_interval, marstek_auto_rs485_control (optional, default",
            "# false: 'true' to drive the battery, e.g. with the outputs).",
            "",
        ]
        model_line = f"  model: {model}"
    lines = header + [
        "defaults:",
        "  marstek_auto_rs485_control: 'false'",
        "",
        *ENERGY_HEAD.splitlines(),
        "",
        "external_components:",
        "  - source: github://SeByDocKy/myESPhome",
        "    components: [marstek]",
        "    refresh: 10s",
        "",
        "modbus_controller:",
        "  - id: ${marstek_name}_fast_modbus_controller",
        "    address: ${marstek_modbus_address}",
        "    modbus_id: ${marstek_modbus_controller}",
        "    update_interval: ${marstek_fast_update_interval}",
        "  # Slow-changing entities (energy totals, versions, schedules...) are polled less often",
        "  - id: ${marstek_name}_slow_modbus_controller",
        "    address: ${marstek_modbus_address}",
        "    modbus_id: ${marstek_modbus_controller}",
        "    update_interval: ${marstek_slow_update_interval}",
        "",
        "marstek:",
        "  id: ${marstek_id}",
        model_line,
        "  modbus_controller_id: ${marstek_name}_fast_modbus_controller",
        "  slow_modbus_controller_id: ${marstek_name}_slow_modbus_controller",
        "  # Enable the RS485 control mode (register 42000) before the first write of a command register (force mode,",
        "  # charge / discharge power...). Leave it false to read only.",
        "  auto_rs485_control: ${marstek_auto_rs485_control}",
        "",
    ]
    sensors = sensor_block(data["sensor"])
    if "ac_power" in data["sensor"]:
        sensors += ENERGY_SENSORS.splitlines()
    lines += sensors + [""]
    for platform in ("text_sensor", "binary_sensor", "switch", "number", "select", "button"):
        if not data[platform]:
            continue
        extra = []
        if platform == "binary_sensor" and not any(s.get("kind") == "connection" for s in data[platform].values()):
            extra = ["    modbus_connection:", f"      name: {NAME}_modbus_connection"]
        lines += flat_block(platform, data[platform], extra) + [""]
    (OUT / ("device_marstek.yaml" if generic else f"device_marstek_{model}.yaml")).write_text(
        "\n".join(lines).rstrip() + "\n"
    )


UPTIME = """\
text_sensor:
  - platform: template
    name: ${name}_uptime
    lambda: |-
      int seconds = (id(uptime_sec).state);
      int days = seconds / (24 * 3600);
      seconds = seconds % (24 * 3600);
      int hours = seconds / 3600;
      seconds = seconds % 3600;
      int minutes = seconds /  60;
      seconds = seconds % 60;
      if ( days ) {
        return { (std::to_string(days) +"d " + std::to_string(hours) +"h " + std::to_string(minutes) +"m "+ std::to_string(seconds) +"s ").c_str() };
      } else if ( hours ) {
        return { (std::to_string(hours) +"h " + std::to_string(minutes) +"m "+ std::to_string(seconds) +"s ").c_str() };
      } else if ( minutes ) {
        return { (std::to_string(minutes) +"m "+ std::to_string(seconds) +"s ").c_str() };
      } else {
        return { (std::to_string(seconds) +"s ").c_str() };
      }
    icon: mdi:clock-start
    update_interval: 113s
"""

PACKAGE_VARS = """\
          marstek_name: 'venus'
          marstek_id: 'venus'
          marstek_modbus_controller: 'modbus_0'
          marstek_modbus_address: '1'
          marstek_fast_update_interval: '10s'
          marstek_slow_update_interval: '60s'
          marstek_auto_rs485_control: 'false'   # 'true' to drive the battery (outputs, dualpidplug)
"""


def test_file(model, transport, generic=False):
    title = registers.MODEL_NAMES[model]
    tcp = transport == "tcp"
    if tcp:
        head = [
            f"# Marstek {title} (Modbus TCP).",
            f"# Register map `{model}`: {registers.MODEL_NOTES[model]}.",
            "# Start read-only (auto_rs485_control: false) and compare the readings with the Marstek app before any write.",
            "# Modbus TCP goes through modbus_tcp_uart of ESPHome PR #20061 (modbus, modbus_base, modbus_tcp_uart; not merged yet:",
            "# its syntax is the one announced for it). It needs a Modbus TCP server in front of the battery: the Ethernet port",
            "# of the Venus E v3 / A / D, or an RS485 <-> Modbus TCP gateway on the RS485 port (Venus E v1/v2).",
            "# The pull request, tcp_uart, modbus_tcp_uart and the modbus bus are declared by pvbrain2's device_modbus_tcp.yaml.",
        ]
        subs = [f"  name: test_marstek_{model}_tcp", "  marstek_ip: '192.168.1.50'", "  marstek_port: '502'"]
        transport_block = ""
        modbus_pkg = """\
  modbus_0:
    url: https://github.com/SeByDocKy/pvbrain2
    ref: main
    refresh: 0s
    files:
      - path: 'pvbrain2/base/device_modbus_tcp.yaml'
        vars:
          modbus_id: 'modbus_0'
          modbus_ip_address: ${marstek_ip}
          modbus_ip_port: ${marstek_port}
          modbus_send_wait_time: '100ms'
          modbus_turnaround_time: '100ms'
"""
    else:
        head = [
            f"# Marstek {title} (Modbus RTU / RS485).",
            f"# Register map `{model}`: {registers.MODEL_NOTES[model]}.",
            "# Start read-only (auto_rs485_control: false) and compare the readings with the Marstek app before any write.",
            "# The ESP32 talks to the RS485 port of the battery through an RS485 <-> TTL converter. Baud rate and parity as set",
            "# on the battery (a third-party guide reports 9600 8N1 by default, 8E1 on some firmware: check yours).",
        ]
        subs = [f"  name: test_marstek_{model}_rtu"]
        transport_block = """\
uart:
  id: uart_0
  tx_pin: GPIO17
  rx_pin: GPIO16
  baud_rate: 9600
  stop_bits: 1
  parity: NONE

"""
        modbus_pkg = """\
  modbus_0:
    url: https://github.com/SeByDocKy/pvbrain2
    ref: main
    refresh: 0s
    files:
      - path: 'pvbrain2/base/device_modbus.yaml'
        vars:
          modbus_id: 'modbus_0'
          modbus_uart_id: uart_0
          modbus_send_wait_time: '100ms'
          modbus_turnaround_time: '100ms'
"""
    out = head + [
        "",
        "substitutions:",
        *subs,
        "  my_hours: '23'",
        "  my_minute: '59'",
        "  my_second: '59'",
        "",
        "esphome:",
        "  name: ${name}",
        "",
        "esp32:",
        "  board: esp32dev",
        "  framework:",
        "    type: esp-idf",
        "",
        "logger:",
        "",
        "wifi:",
        "  ssid: !secret wifi_ssid",
        "  password: !secret wifi_password",
        "",
        "debug:",
        "  update_interval: 5s",
        "",
        "time:",
        "  - platform: sntp",
        "    id: my_time",
        "",
    ]
    text = "\n".join(out) + "\n" + transport_block
    text += "packages:\n\n" + modbus_pkg + "\n"
    text += (
        "  venus:\n"
        "    url: https://github.com/SeByDocKy/myESPhome\n"
        "    ref: main\n"
        "    refresh: 0s\n"
        "    files:\n"
        f"      - path: 'code/device_marstek{'' if generic else '_' + model}.yaml'\n"
        "        vars:\n" + (f"          marstek_model: '{model}'   # a | d | e_v12 | e_v3\n" if generic else "") + PACKAGE_VARS + "\n"
    )
    text += (
        "sensor:\n"
        "  - platform: wifi_signal\n"
        "    name: ${name}_wifi_power\n"
        "    id: wifi_power\n"
        "    update_interval: 5s\n"
        "\n"
        "  - platform: uptime\n"
        "    id: uptime_sec\n"
        "\n"
        "  - platform: debug\n"
        "    free:\n"
        "      name: ${name}_heap_free\n"
        "    loop_time:\n"
        "      name: ${name}_loop_time\n"
        "\n"
    )
    text += UPTIME
    if generic:
        text = text.replace(f"test_marstek_{model}_{transport}", "test_marstek")
        (HERE.parent / "test_marstek.yaml").write_text(text)
    else:
        (OUT / f"test_marstek_{model}_{transport}.yaml").write_text(text)


def main():
    package(None, common_data())
    test_file("e_v3", "tcp", generic=True)
    for model, data in registers.REGISTERS.items():
        package(model, data)
        for transport in ("tcp", "rtu"):
            test_file(model, transport)
        print("wrote", model)


if __name__ == "__main__":
    main()
