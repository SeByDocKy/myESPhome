import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor
from esphome.const import DEVICE_CLASS_CONNECTIVITY, DEVICE_CLASS_PROBLEM, ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA

DEPENDENCIES = ["samduo"]

CONF_CONNECTED = "connected"
CONF_EXTERNAL_CONTROL_BLOCKED = "external_control_blocked"

CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(CONF_CONNECTED): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_CONNECTIVITY,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:lan-connect",
        ),
        cv.Optional(CONF_EXTERNAL_CONTROL_BLOCKED): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:alert-circle",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    if CONF_CONNECTED in config:
        var = await binary_sensor.new_binary_sensor(config[CONF_CONNECTED])
        cg.add(hub.set_connected_binary_sensor(var))
    if CONF_EXTERNAL_CONTROL_BLOCKED in config:
        var = await binary_sensor.new_binary_sensor(config[CONF_EXTERNAL_CONTROL_BLOCKED])
        cg.add(hub.set_blocked_binary_sensor(var))
