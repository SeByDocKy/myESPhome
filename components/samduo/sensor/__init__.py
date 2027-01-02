import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_CELSIUS,
    UNIT_HERTZ,
    UNIT_KILOWATT_HOURS,
    UNIT_PERCENT,
    UNIT_SECOND,
    UNIT_VOLT,
    UNIT_WATT,
)

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA

DEPENDENCIES = ["samduo"]

CONF_AC = "ac"
CONF_BATTERY = "battery"


def _schema(unit, device_class, accuracy, icon, state_class=STATE_CLASS_MEASUREMENT, **kwargs):
    if device_class is not None:
        kwargs["device_class"] = device_class
    if unit is not None:
        kwargs["unit_of_measurement"] = unit
    return sensor.sensor_schema(accuracy_decimals=accuracy, state_class=state_class, icon=icon, **kwargs)


_DIAG = dict(entity_category=ENTITY_CATEGORY_DIAGNOSTIC)

# (block, key, schema). The position in this list MUST match the SensorKind enum in samduo.h.
SENSORS = [
    (CONF_AC, "grid_power", _schema(UNIT_WATT, DEVICE_CLASS_POWER, 0, "mdi:power")),
    (CONF_AC, "offgrid_power", _schema(UNIT_WATT, DEVICE_CLASS_POWER, 0, "mdi:power-plug-off")),
    (CONF_AC, "grid_voltage", _schema(UNIT_VOLT, DEVICE_CLASS_VOLTAGE, 1, "mdi:sine-wave")),
    (CONF_AC, "offgrid_voltage", _schema(UNIT_VOLT, DEVICE_CLASS_VOLTAGE, 1, "mdi:sine-wave")),
    (CONF_AC, "grid_frequency", _schema(UNIT_HERTZ, DEVICE_CLASS_FREQUENCY, 1, "mdi:sine-wave")),
    (CONF_AC, "energy_charged",
     _schema(UNIT_KILOWATT_HOURS, DEVICE_CLASS_ENERGY, 3, "mdi:battery-arrow-down", STATE_CLASS_TOTAL_INCREASING)),
    (CONF_AC, "energy_discharged",
     _schema(UNIT_KILOWATT_HOURS, DEVICE_CLASS_ENERGY, 3, "mdi:battery-arrow-up", STATE_CLASS_TOTAL_INCREASING)),
    (CONF_BATTERY, "soc", _schema(UNIT_PERCENT, DEVICE_CLASS_BATTERY, 1, "mdi:battery")),
    (CONF_BATTERY, "soh", _schema(UNIT_PERCENT, None, 1, "mdi:battery-heart-variant", **_DIAG)),
    (CONF_BATTERY, "voltage", _schema(UNIT_VOLT, DEVICE_CLASS_VOLTAGE, 1, "mdi:sine-wave")),
    (None, "temperature_1", _schema(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE, 1, "mdi:thermometer")),
    (None, "temperature_2", _schema(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE, 1, "mdi:thermometer")),
    (None, "inverter_state", _schema(None, None, 0, "mdi:numeric", **_DIAG)),
    (None, "error_code", _schema(None, None, 0, "mdi:alert-circle-outline", **_DIAG)),
    (None, "control_time_left", _schema(UNIT_SECOND, DEVICE_CLASS_DURATION, 0, "mdi:timer-outline", **_DIAG)),
]


def _block(name):
    return cv.Schema({cv.Optional(key): schema for block, key, schema in SENSORS if block == name})


CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(CONF_AC): _block(CONF_AC),
        cv.Optional(CONF_BATTERY): _block(CONF_BATTERY),
        **{cv.Optional(key): schema for block, key, schema in SENSORS if block is None},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    for kind, (block, key, _s) in enumerate(SENSORS):
        conf = config if block is None else config.get(block, {})
        if key in conf:
            var = await sensor.new_sensor(conf[key])
            cg.add(hub.set_sensor(kind, var))
