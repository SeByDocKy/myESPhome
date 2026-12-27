import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_CONNECTIVITY, DEVICE_CLASS_PROBLEM, ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_DAREN_BMS_ID, DAREN_BMS_PLATFORM_SCHEMA

DEPENDENCIES = ["daren_bms"]

ENTITIES = {
    "online": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_CONNECTIVITY, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "charge_mosfet": binary_sensor.binary_sensor_schema(icon="mdi:electric-switch"),
    "discharge_mosfet": binary_sensor.binary_sensor_schema(icon="mdi:electric-switch"),
    "balancing": binary_sensor.binary_sensor_schema(icon="mdi:scale-balance"),
    "protection": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM, icon="mdi:alert-circle-outline"),
    "alarm": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM, icon="mdi:alert-outline"),
}

CONFIG_SCHEMA = DAREN_BMS_PLATFORM_SCHEMA.extend({cv.Optional(key): schema for key, schema in ENTITIES.items()})


async def to_code(config):
    pack = await cg.get_variable(config[CONF_DAREN_BMS_ID])
    for key in ENTITIES:
        if conf := config.get(key):
            cg.add(getattr(pack, f"set_{key}_binary_sensor")(await binary_sensor.new_binary_sensor(conf)))
