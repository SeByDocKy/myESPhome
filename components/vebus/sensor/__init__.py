import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_TEMPERATURE,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
)

from .. import CONF_VEBUS_ID, VEBusComponent

DEPENDENCIES = ["vebus"]

CONF_DC_CURRENT = "dc_current"
CONF_AC_INPUT_LIMIT_MIN = "ac_input_limit_min"
CONF_AC_INPUT_LIMIT_MAX = "ac_input_limit_max"
CONF_AC_INPUT_LIMIT_ACTUAL = "ac_input_limit_actual"
CONF_FRAMES_RECEIVED = "frames_received"
CONF_CHECKSUM_ERRORS = "checksum_errors"


def _current(icon):
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_AMPERE,
        device_class=DEVICE_CLASS_CURRENT,
        state_class=STATE_CLASS_MEASUREMENT,
        accuracy_decimals=1,
        icon=icon,
    )


def _counter():
    return sensor.sensor_schema(
        state_class=STATE_CLASS_TOTAL_INCREASING,
        accuracy_decimals=0,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:counter",
    )


SENSORS = {
    CONF_DC_CURRENT: _current("mdi:current-dc"),
    CONF_TEMPERATURE: sensor.sensor_schema(
        unit_of_measurement=UNIT_CELSIUS,
        device_class=DEVICE_CLASS_TEMPERATURE,
        state_class=STATE_CLASS_MEASUREMENT,
        accuracy_decimals=1,
        icon="mdi:thermometer",
    ),
    CONF_AC_INPUT_LIMIT_MIN: _current("mdi:current-ac"),
    CONF_AC_INPUT_LIMIT_MAX: _current("mdi:current-ac"),
    CONF_AC_INPUT_LIMIT_ACTUAL: _current("mdi:current-ac"),
    CONF_FRAMES_RECEIVED: _counter(),
    CONF_CHECKSUM_ERRORS: _counter(),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_VEBUS_ID): cv.use_id(VEBusComponent),
        **{cv.Optional(key): schema for key, schema in SENSORS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_VEBUS_ID])
    for key in SENSORS:
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(hub, f"set_{key}_sensor")(sens))
