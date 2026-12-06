"""Register tables of the SRNE MPPT solar charge controllers (ML24xx / ML48xx family, Modbus RTU).

Every entity of every platform is described here: the Python side of each platform builds its schema from these
tables and generates the C++ `configure()` calls from them.

Register areas and the modbus_controller that polls them:

    0x000A-0x001A  system information          slow  (slow_modbus_controller_id)
    0x0100-0x010A  PV / battery / load, load switch   fast  (modbus_controller_id)
    0x010B-0x011E  statistics of the day, history      slow
    0x0120-0x0122  charging mode, street light, faults  fast
    0xE001-0xE014  battery parameters           slow
    0xE01D         load working mode            slow

Without `slow_modbus_controller_id` everything is polled by the fast controller.
"""

from __future__ import annotations

# Register of the system voltage setting (high byte) / recognized voltage (low byte)
REG_BATTERY_SETTING = 0xE003
# The ten battery voltage parameters, written together with one function 0x10 frame
REG_VOLTAGE_FIRST = 0xE005
REG_VOLTAGE_LAST = 0xE00E
REG_LOAD_SWITCH = 0x010A
REG_LOAD_MODE = 0xE01D

# Registers bridged by the controller even though the previous item is not adjacent (unused registers in between)
BRIDGE_REGISTERS = frozenset({0x0113, 0xE010})


def is_slow(register):
    """True when the register is polled by the slow controller."""
    if register is None:
        return False
    return (0x000A <= register <= 0x001A) or (0x010B <= register <= 0x011E) or register >= 0xE000


# vtype: U_WORD | S_WORD | U_DWORD (two registers, high word first)
# mask: bits of the register that belong to the entity; sign: bit that carries the sign (sign + magnitude)


def _spec(
    register,
    vtype="U_WORD",
    mask=None,
    sign=None,
    scale=1.0,
    unit=None,
    icon=None,
    device_class=None,
    state_class=None,
    precision=0,
    category=None,
    voltage_param=False,
    calc=None,
    count=None,
):
    spec = {
        "register": register,
        "vtype": vtype,
        "count": count if count is not None else (2 if vtype == "U_DWORD" else 1),
        "mask": mask if mask is not None else 0xFFFF,
        "sign": sign if sign is not None else 0,
        "scale": scale,
        "precision": precision,
        "voltage_param": voltage_param,
        "calc": calc,
    }
    if unit is not None:
        spec["unit"] = unit
    if icon is not None:
        spec["icon"] = icon
    if device_class is not None:
        spec["device_class"] = device_class
    if state_class is not None:
        spec["state_class"] = state_class
    if category is not None:
        spec["category"] = category
    return spec


V = dict(unit="V", device_class="voltage", state_class="measurement", icon="mdi:sine-wave")
A = dict(unit="A", device_class="current", state_class="measurement", icon="mdi:current-dc")
W = dict(unit="W", device_class="power", state_class="measurement", icon="mdi:power")
DIAG = "diagnostic"

# ---------------------------------------------------------------------------------------------------------------
# sensor
# ---------------------------------------------------------------------------------------------------------------
SENSORS = {
    # ---- System information -------------------------------------------------------------------------------
    "max_voltage_supported": _spec(0x000A, mask=0xFF00, category=DIAG, **V),
    "rated_charging_current": _spec(0x000A, mask=0x00FF, category=DIAG, **A),
    "rated_discharging_current": _spec(0x000B, mask=0xFF00, category=DIAG, **A),
    "software_version": _spec(0x0014, "U_DWORD", icon="mdi:chip", category=DIAG),
    "hardware_version": _spec(0x0016, "U_DWORD", icon="mdi:chip", category=DIAG),
    "product_serial_number": _spec(0x0018, "U_DWORD", icon="mdi:identifier", category=DIAG),
    "modbus_address": _spec(0x001A, mask=0x00FF, icon="mdi:numeric", state_class="measurement", category=DIAG),
    # ---- Controller dynamic information ---------------------------------------------------------------------
    "battery_soc": _spec(0x0100, unit="%", device_class="battery", state_class="measurement", icon="mdi:percent"),
    "battery_voltage": _spec(0x0101, scale=0.1, precision=1, **V),
    "charging_current": _spec(0x0102, scale=0.01, precision=2, **A),
    "device_temperature": _spec(
        0x0103, mask=0x7F00, sign=0x8000, unit="°C", device_class="temperature", state_class="measurement",
        icon="mdi:thermometer",
    ),
    "battery_temperature": _spec(
        0x0103, mask=0x007F, sign=0x0080, unit="°C", device_class="temperature", state_class="measurement",
        icon="mdi:thermometer",
    ),
    "load_dc_voltage": _spec(0x0104, scale=0.1, precision=1, **V),
    "load_dc_current": _spec(0x0105, scale=0.01, precision=2, **A),
    "load_dc_power": _spec(0x0106, **W),
    # ---- Solar panel -------------------------------------------------------------------------------------
    "pv_voltage": _spec(0x0107, scale=0.1, precision=1, **V),
    "pv_current": _spec(0x0108, scale=0.01, precision=2, **A),
    "pv_power": _spec(0x0109, **W),
    # ---- Battery statistics of the day --------------------------------------------------------------------
    "battery_minimum_voltage_today": _spec(0x010B, scale=0.1, precision=1, **V),
    "battery_maximum_voltage_today": _spec(0x010C, scale=0.1, precision=1, **V),
    "battery_maximum_charging_current_today": _spec(0x010D, scale=0.01, precision=2, **A),
    "battery_maximum_discharging_current_today": _spec(0x010E, scale=0.01, precision=2, **A),
    "battery_maximum_charging_power_current_today": _spec(0x010F, **W),
    "battery_maximum_discharging_power_current_today": _spec(0x0110, **W),
    "energy_generation_today": _spec(
        0x0113, scale=0.001, precision=1, unit="kWh", device_class="energy", state_class="total_increasing",
        icon="mdi:power",
    ),
    "energy_consumption_today": _spec(
        0x0114, scale=0.001, precision=1, unit="kWh", device_class="energy", state_class="total_increasing",
        icon="mdi:power",
    ),
    # ---- Historical data -----------------------------------------------------------------------------------
    "total_number_operating_day": _spec(0x0115, state_class="measurement", icon="mdi:calendar-today"),
    "total_number_battery_overdischarge": _spec(0x0116, state_class="measurement", icon="mdi:flash-alert"),
    "total_number_battery_fullcharge": _spec(0x0117, state_class="measurement", icon="mdi:battery-charging-high"),
    "total_charging_ah_battery": _spec(0x0118, "U_DWORD", unit="Ah", icon="mdi:counter"),
    "total_discharging_ah_battery": _spec(0x011A, "U_DWORD", unit="Ah", icon="mdi:counter"),
    "energy_generation_total": _spec(
        0x011C, "U_DWORD", scale=0.001, precision=1, unit="kWh", device_class="energy",
        state_class="total_increasing", icon="mdi:power",
    ),
    "energy_consumption_total": _spec(
        0x011E, "U_DWORD", scale=0.001, precision=1, unit="kWh", device_class="energy",
        state_class="total_increasing", icon="mdi:power",
    ),
    "street_brightness_level": _spec(0x0120, mask=0x7F00, unit="%", icon="mdi:outdoor-lamp"),
    "warnings_and_errors_hi": _spec(0x0121, icon="mdi:alert-circle", category=DIAG),
    "warnings_and_errors_low": _spec(0x0122, icon="mdi:alert-circle", category=DIAG),
    # ---- Battery parameters ---------------------------------------------------------------------------------
    "charging_current_limit": _spec(0xE001, scale=0.01, precision=0, **A),
    "battery_capacity": _spec(0xE002, unit="Ah", icon="mdi:car-battery"),
    "battery_voltage_setting": _spec(REG_BATTERY_SETTING, mask=0xFF00, unit="V", device_class="voltage",
                                     state_class="measurement", icon="mdi:car-battery"),
    "battery_voltage_recognized": _spec(REG_BATTERY_SETTING, mask=0x00FF, unit="V", device_class="voltage",
                                        state_class="measurement", icon="mdi:car-battery"),
    "battery_type": _spec(0xE004, icon="mdi:car-battery"),
    # The ten voltage parameters: register x 0.1 V x battery coefficient (12 V -> 1, 24 V -> 2, 36 V -> 3, 48 V -> 4)
    "over_voltage_threshold": _spec(0xE005, scale=0.1, precision=1, voltage_param=True, **V),
    "charging_voltage_limit": _spec(0xE006, scale=0.1, precision=1, voltage_param=True, **V),
    "equalizing_charge_voltage": _spec(0xE007, scale=0.1, precision=1, voltage_param=True, **V),
    "boost_voltage": _spec(0xE008, scale=0.1, precision=1, voltage_param=True, **V),
    "float_voltage": _spec(0xE009, scale=0.1, precision=1, voltage_param=True, **V),
    "boost_charging_recovery_voltage": _spec(0xE00A, scale=0.1, precision=1, voltage_param=True, **V),
    "over_discharge_recovery_voltage": _spec(0xE00B, scale=0.1, precision=1, voltage_param=True, **V),
    "under_voltage_warning": _spec(0xE00C, scale=0.1, precision=1, voltage_param=True, **V),
    "over_discharge_voltage": _spec(0xE00D, scale=0.1, precision=1, voltage_param=True, **V),
    "discharge_limit_voltage": _spec(0xE00E, scale=0.1, precision=1, voltage_param=True, **V),
    # ---- Delays and compensation ------------------------------------------------------------------------------
    "overdischarge_time_delay": _spec(0xE010, unit="s", state_class="measurement", icon="mdi:timer-sand"),
    "equalizing_charging_time": _spec(0xE011, unit="min", state_class="measurement", icon="mdi:timer-sand"),
    "boost_charging_time": _spec(0xE012, unit="min", state_class="measurement", icon="mdi:timer-sand"),
    "equalizing_charging_interval": _spec(0xE013, unit="day", state_class="measurement", icon="mdi:timer-sand"),
    "temperature_compensation_factor": _spec(
        0xE014, scale=-1.0, unit="mV/°C/2V", state_class="measurement", icon="mdi:thermometer"
    ),
    "load_working_mode": _spec(REG_LOAD_MODE, icon="mdi:account-hard-hat"),
    # ---- Values computed by the component ------------------------------------------------------------------
    # battery voltage x charging current
    "charging_power": _spec(0x0101, count=2, precision=2, calc="charging_power", **W),
    # charging power / PV power
    "pv_battery_ratio": _spec(
        0x0101, count=9, precision=1, calc="pv_battery_ratio", unit="%", state_class="measurement",
        icon="mdi:percent",
    ),
    # system voltage / 12 V, deduced from the system voltage setting
    "battery_coefficient": _spec(
        REG_BATTERY_SETTING, calc="battery_coefficient", state_class="measurement", icon="mdi:numeric"
    ),
}

# ---------------------------------------------------------------------------------------------------------------
# binary_sensor
# ---------------------------------------------------------------------------------------------------------------
BINARY_SENSORS = {
    "load_dc_charging_status": _spec(REG_LOAD_SWITCH, mask=0x0001, icon="mdi:account-hard-hat"),
    "street_light_status": _spec(0x0120, mask=0x8000, icon="mdi:outdoor-lamp"),
    # no register: ON while the controller answers on the Modbus bus
    "status": {"register": None, "count": 0, "vtype": "U_WORD", "mask": 0xFFFF, "sign": 0,
               "device_class": "connectivity", "category": DIAG},
}

# ---------------------------------------------------------------------------------------------------------------
# text_sensor
# ---------------------------------------------------------------------------------------------------------------
TEXT_SENSORS = {
    "product_model": {"kind": "product_model", "register": 0x000C, "count": 8, "mask": 0xFFFF,
                      "icon": "mdi:information-outline", "category": DIAG},
    "product_type": {"kind": "product_type", "register": 0x000B, "count": 1, "mask": 0x00FF,
                     "icon": "mdi:information-outline", "category": DIAG},
    "charging_mode": {"kind": "charging_mode", "register": 0x0120, "count": 1, "mask": 0x00FF,
                      "icon": "mdi:list-status"},
    "battery_type": {"kind": "battery_type", "register": 0xE004, "count": 1, "mask": 0xFFFF,
                     "icon": "mdi:car-battery"},
    "warnings_and_errors_hi": {"kind": "faults_hi", "register": 0x0121, "count": 1, "mask": 0xFFFF,
                               "icon": "mdi:alert-circle"},
    "warnings_and_errors_low": {"kind": "faults_low", "register": 0x0122, "count": 1, "mask": 0xFFFF,
                                "icon": "mdi:alert-circle"},
}

# ---------------------------------------------------------------------------------------------------------------
# number
# ---------------------------------------------------------------------------------------------------------------
CONFIG = "config"


def _number(register, lo, hi, step, scale=1.0, unit=None, icon=None, device_class=None, voltage_param=False):
    spec = {"register": register, "min": lo, "max": hi, "step": step, "scale": scale,
            "voltage_param": voltage_param, "category": CONFIG}
    if unit is not None:
        spec["unit"] = unit
    if icon is not None:
        spec["icon"] = icon
    if device_class is not None:
        spec["device_class"] = device_class
    return spec


def _voltage_number(register, lo, hi):
    # Limits for a 12 V battery: they are multiplied by the battery coefficient for 24 / 36 / 48 V batteries
    return _number(register, lo, hi, 0.1, scale=0.1, unit="V", icon="mdi:sine-wave", device_class="voltage",
                   voltage_param=True)


NUMBERS = {
    "overdischarge_time_delay": _number(0xE010, 0, 120, 1, unit="s", icon="mdi:timer-sand"),
    "equalizing_charging_time": _number(0xE011, 0, 300, 10, unit="min", icon="mdi:timer-sand"),
    "boost_charging_time": _number(0xE012, 0, 300, 10, unit="min", icon="mdi:timer-sand"),
    "equalizing_charging_interval": _number(0xE013, 0, 255, 5, unit="day", icon="mdi:timer-sand"),
    # The register holds the absolute value, the controller applies the negative sign
    "temperature_compensation_coefficient": _number(0xE014, -5, 0, 1, scale=-1.0, unit="mV/°C/2V",
                                                    icon="mdi:thermometer"),
    "charging_current_limit": _number(0xE001, 2, 100, 2, scale=0.01, unit="A", icon="mdi:current-dc",
                                      device_class="current"),
    "battery_capacity": _number(0xE002, 50, 1500, 10, unit="Ah", icon="mdi:car-battery"),
    "over_voltage_threshold": _voltage_number(0xE005, 14, 16),
    "charging_voltage_limit": _voltage_number(0xE006, 14, 15.5),
    "equalizing_charge_voltage": _voltage_number(0xE007, 12, 14.5),
    "boost_voltage": _voltage_number(0xE008, 12, 14.5),
    "float_voltage": _voltage_number(0xE009, 12, 14.5),
    "boost_charging_recovery_voltage": _voltage_number(0xE00A, 12, 14.5),
    "over_discharge_recovery_voltage": _voltage_number(0xE00B, 11, 13),
    "under_voltage_warning": _voltage_number(0xE00C, 11, 12.6),
    "over_discharge_voltage": _voltage_number(0xE00D, 10, 12),
    "discharge_limit_voltage": _voltage_number(0xE00E, 9.8, 12),
}

# ---------------------------------------------------------------------------------------------------------------
# select
# ---------------------------------------------------------------------------------------------------------------
SELECTS = {
    "battery_type": {
        "register": 0xE004, "mask": 0xFFFF, "icon": "mdi:car-battery", "category": CONFIG,
        "options": {"User defined": 0, "Open (FLD)": 1, "Sealed (SLD)": 2, "Gel": 3, "Lithium": 4},
    },
    # High byte of 0xE003 = 12 V x battery coefficient. The low byte (recognized voltage) is kept when writing.
    "battery_voltage_setting": {
        "register": REG_BATTERY_SETTING, "mask": 0xFF00, "icon": "mdi:car-battery", "category": CONFIG,
        "voltage_setting": True,
        "options": {"12V": 12, "24V": 24, "36V": 36, "48V": 48, "User defined": 60},
    },
    "load_charging_mode": {
        "register": REG_LOAD_MODE, "mask": 0xFFFF, "icon": "mdi:list-status", "category": CONFIG,
        "options": {
            "Sole control, light control over on/off of load": 0,
            **{f"Load turned on by light control and goes off after +{h}h": h for h in range(1, 15)},
            "Manual mode": 15,
            "Debugging mode": 16,
            "Normal mode": 17,
        },
    },
}

# ---------------------------------------------------------------------------------------------------------------
# switch
# ---------------------------------------------------------------------------------------------------------------
SWITCHES = {
    # Writes the load on/off command register directly
    "load_on_off_command": {"kind": "relay", "register": REG_LOAD_SWITCH, "mask": 0x0001,
                            "icon": "mdi:power-socket"},
    # Same register, but goes through the manual mode of the load first (see README)
    "load_dc_on_off_command": {"kind": "manual", "register": REG_LOAD_SWITCH, "mask": 0x0001,
                               "icon": "mdi:power-socket"},
}

# ---------------------------------------------------------------------------------------------------------------
# button
# ---------------------------------------------------------------------------------------------------------------
BUTTONS = {
    "refresh": {"kind": "refresh", "icon": "mdi:refresh", "category": DIAG},
    "load_on": {"kind": "load_on", "icon": "mdi:power-plug"},
    "load_off": {"kind": "load_off", "icon": "mdi:power-plug-off"},
}
