import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv

from .. import CONF_DAREN_BMS_ID, DAREN_BMS_PLATFORM_SCHEMA

DEPENDENCIES = ["daren_bms"]

CELLS = 16
TEMPERATURES = 4


def _schema(unit, device_class, state_class, decimals, icon):
    args = {"accuracy_decimals": decimals, "icon": icon}
    if unit is not None:
        args["unit_of_measurement"] = unit
    if device_class is not None:
        args["device_class"] = device_class
    if state_class is not None:
        args["state_class"] = state_class
    return sensor.sensor_schema(**args)


# key: (unit, device class, state class, decimals, icon)
SENSORS = {
    "voltage": ("V", "voltage", "measurement", 2, "mdi:sine-wave"),
    "current": ("A", "current", "measurement", 2, "mdi:current-dc"),
    "power": ("W", "power", "measurement", 1, "mdi:power"),
    "state_of_charge": ("%", "battery", "measurement", 2, "mdi:battery"),
    "state_of_health": ("%", None, "measurement", 0, "mdi:battery-heart-variant"),
    "remaining_capacity": ("Ah", None, "measurement", 2, "mdi:battery-charging"),
    "full_capacity": ("Ah", None, "measurement", 2, "mdi:battery-high"),
    "cycle_count": (None, None, "total_increasing", 0, "mdi:battery-sync"),
    "min_cell_voltage": ("V", "voltage", "measurement", 3, "mdi:sine-wave"),
    "max_cell_voltage": ("V", "voltage", "measurement", 3, "mdi:sine-wave"),
    "delta_cell_voltage": ("V", "voltage", "measurement", 3, "mdi:delta"),
    "ambient_temperature": ("°C", "temperature", "measurement", 1, "mdi:thermometer"),
    "pack_temperature": ("°C", "temperature", "measurement", 1, "mdi:thermometer"),
    "mos_temperature": ("°C", "temperature", "measurement", 1, "mdi:thermometer"),
    "design_capacity": ("Ah", None, None, 2, "mdi:battery-outline"),
    "total_charge_capacity": ("Ah", None, "total_increasing", 0, "mdi:counter"),
    "total_discharge_capacity": ("Ah", None, "total_increasing", 0, "mdi:counter"),
    "total_charge_energy": ("kWh", "energy", "total_increasing", 2, "mdi:counter"),
    "total_discharge_energy": ("kWh", "energy", "total_increasing", 2, "mdi:counter"),
    "overcharge_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
    "overdischarge_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
    "overcurrent_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
    "temperature_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
    "short_circuit_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
    "mos_temperature_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
    "ambient_high_temperature_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
    "ambient_low_temperature_protection_count": (None, None, "total_increasing", 0, "mdi:counter"),
}

CONFIG_SCHEMA = DAREN_BMS_PLATFORM_SCHEMA.extend(
    {
        **{cv.Optional(key): _schema(*args) for key, args in SENSORS.items()},
        **{
            cv.Optional(f"cell_voltage_{i}"): _schema("V", "voltage", "measurement", 3, "mdi:sine-wave")
            for i in range(1, CELLS + 1)
        },
        **{
            cv.Optional(f"temperature_{i}"): _schema("°C", "temperature", "measurement", 1, "mdi:thermometer")
            for i in range(1, TEMPERATURES + 1)
        },
    }
)


async def to_code(config):
    pack = await cg.get_variable(config[CONF_DAREN_BMS_ID])
    for key in SENSORS:
        if conf := config.get(key):
            cg.add(getattr(pack, f"set_{key}_sensor")(await sensor.new_sensor(conf)))
    for i in range(1, CELLS + 1):
        if conf := config.get(f"cell_voltage_{i}"):
            cg.add(pack.set_cell_voltage_sensor(i - 1, await sensor.new_sensor(conf)))
    for i in range(1, TEMPERATURES + 1):
        if conf := config.get(f"temperature_{i}"):
            cg.add(pack.set_temperature_sensor(i - 1, await sensor.new_sensor(conf)))
