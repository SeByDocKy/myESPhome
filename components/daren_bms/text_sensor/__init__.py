import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_DAREN_BMS_ID, DAREN_BMS_PLATFORM_SCHEMA

DEPENDENCIES = ["daren_bms"]

ENTITIES = {
    "serial_number": text_sensor.text_sensor_schema(icon="mdi:identifier", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "software_version": text_sensor.text_sensor_schema(icon="mdi:chip", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "model": text_sensor.text_sensor_schema(icon="mdi:information-outline", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "alarms": text_sensor.text_sensor_schema(icon="mdi:alert-outline"),
    "balancing_cells": text_sensor.text_sensor_schema(icon="mdi:scale-balance"),
}

CONFIG_SCHEMA = DAREN_BMS_PLATFORM_SCHEMA.extend({cv.Optional(key): schema for key, schema in ENTITIES.items()})


async def to_code(config):
    pack = await cg.get_variable(config[CONF_DAREN_BMS_ID])
    for key in ENTITIES:
        if conf := config.get(key):
            cg.add(getattr(pack, f"set_{key}_text_sensor")(await text_sensor.new_text_sensor(conf)))
