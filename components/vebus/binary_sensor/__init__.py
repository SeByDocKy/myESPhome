import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_PROBLEM,
    ENTITY_CATEGORY_DIAGNOSTIC,
)

from .. import CONF_VEBUS_ID, VEBusComponent

DEPENDENCIES = ["vebus"]

BINARY_SENSORS = {
    "sync": binary_sensor.binary_sensor_schema(
        device_class=DEVICE_CLASS_CONNECTIVITY,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "mains_on": binary_sensor.binary_sensor_schema(icon="mdi:transmission-tower"),
    "inverter_on": binary_sensor.binary_sensor_schema(icon="mdi:sine-wave"),
    "bulk": binary_sensor.binary_sensor_schema(icon="mdi:battery-charging-low"),
    "absorption": binary_sensor.binary_sensor_schema(icon="mdi:battery-charging-high"),
    "float": binary_sensor.binary_sensor_schema(icon="mdi:battery-charging-100"),
    "overload": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM),
    "low_battery": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM),
    "over_temperature": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM),
    # The entries below need listen_only: false
    "virtual_switch": binary_sensor.binary_sensor_schema(icon="mdi:toggle-switch"),
    "ignore_ac_input": binary_sensor.binary_sensor_schema(icon="mdi:transmission-tower-off"),
    "relay": binary_sensor.binary_sensor_schema(icon="mdi:electric-switch"),
    "ess_assistant": binary_sensor.binary_sensor_schema(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:puzzle-check"
    ),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_VEBUS_ID): cv.use_id(VEBusComponent),
        **{cv.Optional(key): schema for key, schema in BINARY_SENSORS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_VEBUS_ID])
    for key in BINARY_SENSORS:
        if key in config:
            sens = await binary_sensor.new_binary_sensor(config[key])
            cg.add(getattr(hub, f"set_{key}_binary_sensor")(sens))
