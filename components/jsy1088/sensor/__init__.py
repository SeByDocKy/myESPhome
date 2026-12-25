import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_POWER_FACTOR,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLTAGE,
    ICON_CURRENT_AC,
    ICON_POWER,
    ICON_THERMOMETER,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_HERTZ,
    UNIT_KILOWATT_HOURS,
    UNIT_VOLT,
    UNIT_WATT,
)

from .. import CHANNELS, CONF_JSY1088_ID, JSY1088_PLATFORM_SCHEMA, jsy1088_ns

DEPENDENCIES = ["jsy1088"]

SensorType = jsy1088_ns.enum("SensorType", True)


def _schema(unit=None, icon=None, device_class=None, decimals=0, state_class=STATE_CLASS_MEASUREMENT):
    kwargs = {"accuracy_decimals": decimals, "state_class": state_class}
    if unit is not None:
        kwargs["unit_of_measurement"] = unit
    if icon is not None:
        kwargs["icon"] = icon
    if device_class is not None:
        kwargs["device_class"] = device_class
    return sensor.sensor_schema(**kwargs)


SENSORS = {
    "voltage": (SensorType.VOLTAGE, _schema(UNIT_VOLT, "mdi:flash-triangle", DEVICE_CLASS_VOLTAGE, 1)),
    "current": (SensorType.CURRENT, _schema(UNIT_AMPERE, ICON_CURRENT_AC, DEVICE_CLASS_CURRENT, 3)),
    "power": (SensorType.POWER, _schema(UNIT_WATT, ICON_POWER, DEVICE_CLASS_POWER, 0)),
    "energy": (
        SensorType.ENERGY,
        _schema(UNIT_KILOWATT_HOURS, "mdi:counter", DEVICE_CLASS_ENERGY, 2, STATE_CLASS_TOTAL_INCREASING),
    ),
    "power_factor": (SensorType.POWER_FACTOR, _schema(None, "mdi:angle-acute", DEVICE_CLASS_POWER_FACTOR, 3)),
    "frequency": (SensorType.FREQUENCY, _schema(UNIT_HERTZ, "mdi:sine-wave", DEVICE_CLASS_FREQUENCY, 2)),
    "temperature": (SensorType.TEMPERATURE, _schema(UNIT_CELSIUS, ICON_THERMOMETER, DEVICE_CLASS_TEMPERATURE, 2)),
}

CONFIG_SCHEMA = JSY1088_PLATFORM_SCHEMA.extend(
    {cv.Optional(f"{key}{ch}"): schema for ch in CHANNELS for key, (_, schema) in SENSORS.items()}
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_JSY1088_ID])
    for ch in CHANNELS:
        for key, (kind, _) in SENSORS.items():
            if conf := config.get(f"{key}{ch}"):
                cg.add(hub.set_sensor(ch - 1, kind, await sensor.new_sensor(conf)))
