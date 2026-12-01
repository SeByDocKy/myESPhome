import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_PROBLEM,
    ENTITY_CATEGORY_DIAGNOSTIC,
)

from .. import CONF_OHMPILOT_ID, OHMPILOT_PLATFORM_SCHEMA

DEPENDENCIES = ["ohmpilot"]

TYPES = {
    "connected": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_CONNECTIVITY, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "temperature_limit": binary_sensor.binary_sensor_schema(icon="mdi:thermometer-alert"),
    "command_timeout": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "adapt_day_curve": binary_sensor.binary_sensor_schema(icon="mdi:chart-bell-curve", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "max_temperature_enabled": binary_sensor.binary_sensor_schema(icon="mdi:thermometer-check", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
}

CONFIG_SCHEMA = OHMPILOT_PLATFORM_SCHEMA.extend({cv.Optional(key): schema for key, schema in TYPES.items()})


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OHMPILOT_ID])
    for key in TYPES:
        if conf := config.get(key):
            var = await binary_sensor.new_binary_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_binary_sensor")(var))
