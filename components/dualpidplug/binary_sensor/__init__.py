import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor
from esphome.const import DEVICE_CLASS_PROBLEM, ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_DUALPIDPLUG_ID, DualPidPlug

DEPENDENCIES = ["dualpidplug"]

CONF_DEADBAND = "deadband"
CONF_METER_LOST = "meter_lost"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUALPIDPLUG_ID): cv.use_id(DualPidPlug),
        cv.Optional(CONF_DEADBAND): binary_sensor.binary_sensor_schema(
            icon="mdi:sleep", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
        cv.Optional(CONF_METER_LOST): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM, entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_DUALPIDPLUG_ID])
    for key, setter in ((CONF_DEADBAND, "set_deadband_binary_sensor"), (CONF_METER_LOST, "set_meter_lost_binary_sensor")):
        if key in config:
            cg.add(getattr(hub, setter)(await binary_sensor.new_binary_sensor(config[key])))
