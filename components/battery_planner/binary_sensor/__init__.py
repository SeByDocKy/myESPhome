import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_BATTERY_PLANNER_ID, BatteryPlanner

DEPENDENCIES = ["battery_planner"]

CONF_PLAN_VALID = "plan_valid"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BATTERY_PLANNER_ID): cv.use_id(BatteryPlanner),
        cv.Optional(CONF_PLAN_VALID): binary_sensor.binary_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:check-circle-outline"
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    if CONF_PLAN_VALID in config:
        b = await binary_sensor.new_binary_sensor(config[CONF_PLAN_VALID])
        cg.add(hub.set_plan_valid_binary_sensor(b))
