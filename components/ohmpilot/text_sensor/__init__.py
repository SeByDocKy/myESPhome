import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import (
    ENTITY_CATEGORY_DIAGNOSTIC,
)

from .. import CONF_OHMPILOT_ID, OHMPILOT_PLATFORM_SCHEMA

DEPENDENCIES = ["ohmpilot"]

TYPES = {
    "manufacturer": text_sensor.text_sensor_schema(icon="mdi:factory", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "model": text_sensor.text_sensor_schema(icon="mdi:water-boiler", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "serial_number": text_sensor.text_sensor_schema(icon="mdi:barcode", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "firmware_version": text_sensor.text_sensor_schema(icon="mdi:chip", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "status": text_sensor.text_sensor_schema(icon="mdi:information-outline"),
    "description": text_sensor.text_sensor_schema(icon="mdi:tag-text", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "connected_to": text_sensor.text_sensor_schema(icon="mdi:link-variant", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "language": text_sensor.text_sensor_schema(icon="mdi:translate", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "heater_mode": text_sensor.text_sensor_schema(icon="mdi:water-boiler-auto", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
}

CONFIG_SCHEMA = OHMPILOT_PLATFORM_SCHEMA.extend({cv.Optional(key): schema for key, schema in TYPES.items()})


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OHMPILOT_ID])
    for key in TYPES:
        if conf := config.get(key):
            var = await text_sensor.new_text_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_text_sensor")(var))
