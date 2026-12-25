import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC, ICON_CHIP

from .. import CONF_JSY1088_ID, JSY1088_PLATFORM_SCHEMA, jsy1088_ns

DEPENDENCIES = ["jsy1088"]

TextType = jsy1088_ns.enum("TextType", True)

TEXTS = {
    "model": TextType.MODEL,
    "hardware_version": TextType.HARDWARE_VERSION,
    "software_version": TextType.SOFTWARE_VERSION,
    "protocol_version": TextType.PROTOCOL_VERSION,
}

CONFIG_SCHEMA = JSY1088_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): text_sensor.text_sensor_schema(icon=ICON_CHIP, entity_category=ENTITY_CATEGORY_DIAGNOSTIC)
        for key in TEXTS
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_JSY1088_ID])
    for key, kind in TEXTS.items():
        if conf := config.get(key):
            cg.add(hub.set_text_sensor(kind, await text_sensor.new_text_sensor(conf)))
