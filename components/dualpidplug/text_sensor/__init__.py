import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor

from .. import CONF_DUALPIDPLUG_ID, DualPidPlug

DEPENDENCIES = ["dualpidplug"]

CONF_MODE = "mode"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUALPIDPLUG_ID): cv.use_id(DualPidPlug),
        cv.Optional(CONF_MODE): text_sensor.text_sensor_schema(icon="mdi:state-machine"),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_DUALPIDPLUG_ID])
    if CONF_MODE in config:
        cg.add(hub.set_mode_text_sensor(await text_sensor.new_text_sensor(config[CONF_MODE])))
