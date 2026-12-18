import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_BATTERY_PLANNER_ID, BatteryPlanner

DEPENDENCIES = ["battery_planner"]

CONF_STATUS = "status"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BATTERY_PLANNER_ID): cv.use_id(BatteryPlanner),
        cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:battery-heart-variant"
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    if CONF_STATUS in config:
        t = await text_sensor.new_text_sensor(config[CONF_STATUS])
        cg.add(hub.set_status_text_sensor(t))
