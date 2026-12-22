"""Register tables of the Indevolt Modbus map (SolidFlex / PowerFlex 2000, 3000 and SolidFlex 1200).

Source: the official register table of INDEVOLT
https://docs.indevolt.com/fr/docs/hardware/open-data/modbus-register-table/
Addresses are the decimal addresses of the table, read with function code 0x03 (holding registers); a 32-bit value
takes two registers, high register first. Some tools show the addresses shifted by one or with a 40001 prefix.

Per ESPHome platform: key -> specification.
  register / count : first holding register and number of 16-bit registers
  vtype            : SensorValueType name of the ESPHome modbus component
  scan             : polling class, 'high' (update_interval) or 'low' (the slow modbus_controller, when there is one)
  kind             : how the registers are decoded (see the platform)
"""

# Battery power sign: the table says "positive = discharging, negative = charging"; the sensor is published with the
# opposite sign (positive = charging, negative = discharging), like inv_power (register 174).
BATTERY_POWER_SCALE = -1

# "master" module (the power module with its integrated pack) then the slave packs 1..5 of the table, named
# pack0 .. pack4 here (the same naming as the `indevolt` component).
PACKS = ("mb", "pack0", "pack1", "pack2", "pack3", "pack4")

SOC_REG = (7593, 7594, 7595, 7596, 7597, 7598)  # uint16, 0.1 %
SOH_REG = (6007, 6119, 6231, 6343, 6455, 6730)  # uint16, %
VOLTAGE_REG = (6010, 6122, 6234, 6346, 6458, 6733)  # uint16, 0.01 V
CURRENT_REG = (6108, 6220, 6332, 6444, 6556, 6831)  # int16, 0.01 A
CYCLES_REG = (6008, 6120, 6232, 6344, 6456, 6731)  # uint32
CELL_TEMP_REG = (6018, 6130, 6242, 6354, 6466, 6741)  # int16, degC (minimum cell temperature)
HEATER_TEMP_REG = (6594, 6626, 6658, 6690, 6722, 6866)  # int16, degC
HEATER_POWER_REG = (6595, 6627, 6659, 6691, 6723, 6867)  # uint16, W
HEATER_STATE_REG = (6593, 6625, 6657, 6689, 6721, 6865)  # 0 off, 1 on
DCDC_STATE_REG = (6588, 6620, 6652, 6684, 6716, 6860)  # 0 standby, 1 charge, 2 discharge, 3 protection
SERIAL_REG = (6022, 6134, 6246, 6358, 6470, 6745)  # string (SERIAL_COUNT registers, to be confirmed)
SERIAL_COUNT = 8

# Firmware versions of the slave modules: (DCDC, BMS) per pack, the master has its own registers (71 / 73)
DCDC_VERSION_REG = (None, 92, 94, 96, 98, 10000)
BMS_VERSION_REG = (71, 93, 95, 97, 99, 10001)


def _sensor(register, vtype, unit=None, device_class=None, state_class="measurement", precision=0, scale=None,
            scan="high", icon=None, category=None, count=None):
    spec = {
        "register": register,
        "count": count if count is not None else (2 if vtype in ("U_DWORD", "S_DWORD") else 1),
        "vtype": vtype,
        "scan": scan,
        "kind": "value",
        "precision": precision,
    }
    for key, value in (
        ("unit", unit),
        ("device_class", device_class),
        ("state_class", state_class),
        ("icon", icon),
        ("category", category),
        ("scale", scale),
    ):
        if value is not None:
            spec[key] = value
    return spec


def _power(register, vtype="S_WORD", icon="mdi:flash", scale=None, scan="high"):
    return _sensor(register, vtype, "W", "power", "measurement", 0, scale, scan, icon)


def _energy(register, icon="mdi:counter"):
    # The device counts in Wh; published in kWh like the `indevolt` component
    return _sensor(register, "U_DWORD", "kWh", "energy", "total_increasing", 3, 0.001, "low", icon)


def _diag(spec):
    spec["category"] = "diagnostic"
    return spec


SENSOR = {
    # ---- Inverter / AC
    "home_power": _power(154, icon="mdi:home-lightning-bolt"),
    "inv_power": _power(174, icon="mdi:transmission-tower"),  # + = AC input (charging), - = AC output
    "inv_voltage": _sensor(110, "U_WORD", "V", "voltage", scale=0.1, precision=1),
    "inv_current": _sensor(103, "U_WORD", "A", "current", scale=0.1, precision=1),
    "inv_frequency": _sensor(116, "U_WORD", "Hz", "frequency", scale=0.01, precision=2),
    "inv_apparent_power": _sensor(118, "S_WORD", "VA", "apparent_power"),
    "inv_reactive_power": _sensor(120, "S_WORD", "var", "reactive_power"),
    "inv_power_factor": _sensor(122, "S_WORD", None, "power_factor", scale=0.001, precision=3),
    "ac_output_power": _power(1284, icon="mdi:transmission-tower-import"),  # inverter + bypass
    "grid_voltage": _sensor(7591, "U_WORD", "V", "voltage", scale=0.1, precision=1),
    "grid_frequency": _sensor(7592, "U_WORD", "Hz", "frequency", scale=0.01, precision=2),
    "bypass_power": _power(7553, icon="mdi:electric-switch"),
    # ---- PV (the ECO / AC models have no PV input)
    "pv_power": _power(2250, "U_WORD", icon="mdi:solar-power"),
    "pv_energy_today": _energy(124, "mdi:solar-power-variant"),
    "pv_energy_total": _energy(7512, "mdi:solar-power-variant"),
    # ---- Battery (whole system)
    "battery_power": _power(6564, icon="mdi:battery-charging", scale=BATTERY_POWER_SCALE),
    "battery_soc": _sensor(7599, "U_WORD", "%", "battery", scale=0.1, precision=1, icon="mdi:battery"),
    "battery_charge_energy_total": _energy(1269, "mdi:battery-arrow-down"),
    "battery_discharge_energy_total": _energy(1271, "mdi:battery-arrow-up"),
    "battery_charge_energy_today": _energy(7519, "mdi:battery-arrow-down"),
    "battery_discharge_energy_today": _energy(7521, "mdi:battery-arrow-up"),
    "remaining_charge_time": _sensor(1282, "U_WORD", "min", "duration", icon="mdi:battery-clock", scan="low"),
    "remaining_discharge_time": _sensor(1283, "U_WORD", "min", "duration", icon="mdi:battery-clock-outline",
                                        scan="low"),
    "no_full_charge_time": _diag(_sensor(7600, "U_WORD", "h", "duration", icon="mdi:timer-sand", scan="low")),
    # ---- Energies
    "ac_input_energy_total": _energy(170, "mdi:transmission-tower-export"),
    "ac_charge_energy_total": _energy(7510, "mdi:transmission-tower-export"),
    "ongrid_output_energy_today": _energy(7549, "mdi:transmission-tower-import"),
    "offgrid_output_energy_today": _energy(7551, "mdi:power-plug-off"),
    "bypass_energy_total": _energy(196, "mdi:electric-switch"),
    "bypass_energy_today": _energy(198, "mdi:electric-switch"),
    "microinverter_energy_total": _energy(7545, "mdi:solar-power-variant"),
    "microinverter_energy_today": _energy(7547, "mdi:solar-power-variant"),
    # ---- Device information (never changes: slow loop)
    "rated_capacity": _diag(_sensor(89, "U_WORD", "kWh", "energy_storage", scale=0.001, precision=2,
                                    icon="mdi:battery-high", scan="low")),
    "max_charge_power": _diag(_power(90, "U_WORD", "mdi:battery-arrow-down", scan="low")),
    "max_discharge_power": _diag(_power(91, "U_WORD", "mdi:battery-arrow-up", scan="low")),
    "rated_output_power": _diag(_power(81, "U_WORD", scan="low")),
    "max_active_power": _diag(_power(83, "U_WORD", scan="low")),
    "ongrid_rated_power": _diag(_power(7541, "U_WORD", scan="low")),
    "offgrid_rated_voltage": _diag(_sensor(7537, "U_WORD", "V", "voltage", scan="low")),
    "offgrid_rated_frequency": _diag(_sensor(7538, "U_WORD", "Hz", "frequency", scan="low")),
    "offgrid_rated_power": _diag(_power(7539, "U_WORD", scan="low")),
    "mppt_channels": _diag(_sensor(78, "U_WORD", None, None, None, scan="low", icon="mdi:solar-panel")),
    "mppt_rated_power": _diag(_power(7540, "U_WORD", scan="low")),
    "max_strings": _diag(_sensor(80, "U_WORD", None, None, None, scan="low", icon="mdi:battery-plus")),
    "shutdown_count": _diag(_sensor(7586, "U_WORD", None, None, "total_increasing", scan="low", icon="mdi:counter")),
}

# PV inputs 1..4: (current 0.01 A, voltage 0.1 V, power W)
for _i, (_c, _v, _p) in enumerate(((2219, 2220, 2221), (2239, 2240, 2241), (2260, 2261, 2262), (2280, 2281, 2282))):
    SENSOR[f"pv{_i}_current"] = _sensor(_c, "U_WORD", "A", "current", scale=0.01, precision=2)
    SENSOR[f"pv{_i}_voltage"] = _sensor(_v, "U_WORD", "V", "voltage", scale=0.1, precision=1)
    SENSOR[f"pv{_i}_power"] = _power(_p, "U_WORD", "mdi:solar-panel")

# Master module and slave packs
for _i, _p in enumerate(PACKS):
    SENSOR[f"{_p}_soc"] = _sensor(SOC_REG[_i], "U_WORD", "%", "battery", scale=0.1, precision=1, icon="mdi:battery")
    SENSOR[f"{_p}_soh"] = _sensor(SOH_REG[_i], "U_WORD", "%", None, icon="mdi:battery-heart-variant", scan="low")
    SENSOR[f"{_p}_voltage"] = _sensor(VOLTAGE_REG[_i], "U_WORD", "V", "voltage", scale=0.01, precision=2)
    SENSOR[f"{_p}_current"] = _sensor(CURRENT_REG[_i], "S_WORD", "A", "current", scale=0.01, precision=2)
    SENSOR[f"{_p}_cycles"] = _diag(_sensor(CYCLES_REG[_i], "U_DWORD", None, None, "total_increasing",
                                           icon="mdi:battery-sync", scan="low"))
    SENSOR[f"{_p}_min_cell_temperature"] = _sensor(CELL_TEMP_REG[_i], "S_WORD", "°C", "temperature",
                                                   icon="mdi:thermometer")
    SENSOR[f"{_p}_heater_temperature"] = _diag(_sensor(HEATER_TEMP_REG[_i], "S_WORD", "°C", "temperature",
                                                       icon="mdi:thermometer"))
    SENSOR[f"{_p}_heater_power"] = _diag(_power(HEATER_POWER_REG[_i], "U_WORD", "mdi:radiator"))


# ---------------------------------------------------------------------------
# binary_sensor
# kind: bool (register != 0), bits_any (any bit of the registers set), connection (reported by the hub)
# ---------------------------------------------------------------------------
BINARY_SENSOR = {
    "modbus_connection": {
        "kind": "connection", "device_class": "connectivity", "category": "diagnostic", "icon": "mdi:lan-connect",
    },
    "fault_active": {
        "register": 140, "count": 2, "scan": "high", "kind": "bits_any", "device_class": "problem",
        "icon": "mdi:alert",
    },
    "bypass_mode_microinverter": {
        "register": 7554, "count": 1, "scan": "low", "kind": "bool", "icon": "mdi:solar-power-variant",
        "category": "diagnostic",
    },
}
for _i, _p in enumerate(PACKS):
    BINARY_SENSOR[f"{_p}_heating"] = {
        "register": HEATER_STATE_REG[_i], "count": 1, "scan": "high", "kind": "bool", "device_class": "heat",
        "category": "diagnostic", "icon": "mdi:radiator",
    }


# ---------------------------------------------------------------------------
# text_sensor
# kind: char (ASCII string), states (value -> label), bits (bit field), version3 / version2 / version1 (decimal
# version number: 14501 -> V1.45.01, 108 -> V1.08, 15 -> V1.5)
# ---------------------------------------------------------------------------
INVERTER_STATES = {
    1: "Off", 2: "Sleep", 3: "Starting", 4: "MPPT", 5: "Throttled", 6: "Shutting down", 7: "Fault", 8: "Standby",
    9: "Grid charge", 10: "Grid discharge", 11: "Off-grid charge", 12: "Off-grid discharge",
    13: "Low-battery charge", 14: "Deep sleep", 15: "Forced full charge", 16: "Off-grid deep sleep",
}
DCDC_STATES = {0: "Standby", 1: "Charge", 2: "Discharge", 3: "Protection"}
FAULT_BITS = {
    1: "DC overvoltage", 2: "AC disconnected", 3: "DC disconnected", 4: "Grid disconnected", 5: "Ground fault",
    6: "AC output short", 7: "Overtemperature", 8: "Overfrequency", 9: "Underfrequency", 10: "AC overvoltage",
    11: "AC undervoltage", 12: "Input short", 13: "Low temperature", 19: "Off-grid overvoltage",
    20: "Off-grid undervoltage", 21: "Off-grid overload",
}


def _text(register, kind, scan="low", icon=None, category="diagnostic", count=1, **extra):
    spec = {"register": register, "count": count, "scan": scan, "kind": kind}
    if icon:
        spec["icon"] = icon
    if category:
        spec["category"] = category
    spec.update(extra)
    return spec


TEXT_SENSOR = {
    "system_state": _text(138, "states", "high", "mdi:state-machine", None, states=INVERTER_STATES),
    "battery_state": _text(6563, "states", "high", "mdi:battery-sync", None,
                           states={0: "Standby", 1: "Charging", 2: "Discharging"}),
    "bypass_mode": _text(7554, "states", "low", "mdi:electric-switch", None,
                         states={0: "EPS mode", 1: "Microinverter mode"}),
    "fault": _text(140, "bits", "high", "mdi:alert-circle-outline", "diagnostic", count=2, bits=FAULT_BITS),
    "grid_standard": _text(7240, "states", "low", "mdi:transmission-tower", "diagnostic", states={
        0: "VDE 4105 (DE)", 1: "G98 (UK)", 2: "EN 50549-10 (NL)", 3: "CEI 0-21 (IT)", 19: "C10/26 (BE)",
        20: "France", 33: "Austria", 34: "Switzerland", 69: "NTS 2.1 (ES)"}),
    "ems_version": _text(70, "version3", icon="mdi:ticket-confirmation-outline"),
    "inverter_version": _text(72, "version2", icon="mdi:ticket-confirmation-outline"),
    "mppt_version": _text(73, "version3", icon="mdi:ticket-confirmation-outline"),
    "modbus_version": _text(7534, "version1", icon="mdi:ticket-confirmation-outline"),
}
for _i, _p in enumerate(PACKS):
    TEXT_SENSOR[f"{_p}_sn"] = _text(SERIAL_REG[_i], "char", icon="mdi:identifier", count=SERIAL_COUNT)
    TEXT_SENSOR[f"{_p}_dcdc_state"] = _text(DCDC_STATE_REG[_i], "states", "high", "mdi:current-dc", "diagnostic",
                                            states=DCDC_STATES)
    TEXT_SENSOR[f"{_p}_bms_version"] = _text(BMS_VERSION_REG[_i], "version3", icon="mdi:battery-check-outline")
    if DCDC_VERSION_REG[_i] is not None:
        TEXT_SENSOR[f"{_p}_dcdc_version"] = _text(DCDC_VERSION_REG[_i], "version3", icon="mdi:current-dc")


# ---------------------------------------------------------------------------
# number: writable registers. The value shown is `register x scale`.
# ---------------------------------------------------------------------------
def _number(register, vtype, minimum, maximum, step=1, unit=None, icon=None, scan="high", category="config",
            scale=None):
    spec = {
        "register": register,
        "count": 2 if vtype in ("U_DWORD", "S_DWORD") else 1,
        "vtype": vtype,
        "min": minimum,
        "max": maximum,
        "step": step,
        "scan": scan,
    }
    for key, value in (("unit", unit), ("icon", icon), ("category", category), ("scale", scale)):
        if value is not None:
            spec[key] = value
    return spec


NUMBER = {
    # The power of the grid meter as the battery sees it (W, + = import). When no meter is connected to the battery,
    # write the measure of an external meter (see the README): the battery regulates its self-consumption on it.
    "meter_power": _number(1247, "S_DWORD", -100000, 100000, 1, "W", "mdi:meter-electric", category=None),
    "realtime_power": _number(1151, "U_WORD", 0, 10800, 1, "W", "mdi:flash", category=None),
    "realtime_end_soc": _number(1152, "U_WORD", 0, 100, 1, "%", "mdi:battery-check", category=None),
    "feed_in_power_limit": _number(1146, "U_WORD", 0, 10800, 1, "W", "mdi:transmission-tower-export"),
    "ac_max_discharge_power": _number(1147, "U_WORD", 0, 3600, 1, "W", "mdi:battery-arrow-up"),
    "ac_charge_speed": _number(1138, "U_WORD", 100, 10800, 1, "W", "mdi:battery-arrow-down"),
    "backup_soc": _number(1142, "U_WORD", 0, 100, 1, "%", "mdi:battery-heart-variant"),
    "offgrid_backup_soc": _number(1154, "U_WORD", 5, 100, 1, "%", "mdi:battery-heart-variant"),
    "standby_timeout": _number(1140, "U_WORD", 0, 255, 1, "h", "mdi:timer-sand", scan="low"),
    "smart_socket_power": _number(7239, "U_WORD", 0, 3600, 1, "W", "mdi:power-socket-eu", scan="low"),
    "force_full_charge_interval": _number(7268, "U_WORD", 0, 60, 1, "d", "mdi:battery-sync", scan="low"),
    "forced_ac_charge_power": _number(7270, "U_WORD", 100, 2400, 1, "W", "mdi:battery-arrow-down", scan="low"),
}


# ---------------------------------------------------------------------------
# select: writable enumerations. options: label -> register value
# ---------------------------------------------------------------------------
def _select(register, options, icon=None, scan="high", category="config"):
    spec = {"register": register, "count": 1, "vtype": "U_WORD", "options": options, "scan": scan}
    if icon:
        spec["icon"] = icon
    if category:
        spec["category"] = category
    return spec


SELECT = {
    # 1 = self-consumption, 4 = real-time control, 6 = user-defined time control (firmware V1.6 and later)
    "system_mode": _select(1144, {"Self-consumption": 1, "Real-time control": 4, "User-defined": 6},
                           "mdi:cog", category=None),
    "realtime_order": _select(1150, {"Standby": 0, "Charge": 1, "Discharge": 2}, "mdi:battery-sync", category=None),
    "led_light": _select(7265, {"Off": 0, "On": 1, "Half brightness": 2}, "mdi:led-strip-variant", scan="low"),
}


# ---------------------------------------------------------------------------
# switch: on / off values written to the register
# ---------------------------------------------------------------------------
def _switch(register, icon=None, scan="high", on=1, off=0, category="config"):
    spec = {"register": register, "count": 1, "vtype": "U_WORD", "on": on, "off": off, "scan": scan}
    if icon:
        spec["icon"] = icon
    if category:
        spec["category"] = category
    return spec


SWITCH = {
    # 1 = a meter is connected (to set when an external meter value is written to meter_power)
    "meter_state": _switch(1246, "mdi:meter-electric", category=None),
    "grid_charging": _switch(1143, "mdi:transmission-tower-export", category=None),
    "bypass": _switch(7266, "mdi:electric-switch", scan="low"),
    "key_load": _switch(7267, "mdi:key", scan="low"),
    "counter_current_charge": _switch(7272, "mdi:swap-horizontal", scan="low"),
    "smart_socket": _switch(7238, "mdi:power-socket-eu", scan="low"),
    "full_charge_calibration": _switch(7271, "mdi:battery-sync", scan="low"),
}


REGISTERS = {
    "sensor": SENSOR,
    "binary_sensor": BINARY_SENSOR,
    "text_sensor": TEXT_SENSOR,
    "number": NUMBER,
    "select": SELECT,
    "switch": SWITCH,
}
