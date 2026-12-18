import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import select
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_BATTERY_PLANNER_ID, BatteryPlanner, battery_planner_ns

DEPENDENCIES = ["battery_planner"]

CONF_CONTROL_MODE = "control_mode"

ControlModeSelect = battery_planner_ns.class_(
    "ControlModeSelect", select.Select, cg.Component, cg.Parented.template(BatteryPlanner)
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BATTERY_PLANNER_ID): cv.use_id(BatteryPlanner),
        cv.Optional(CONF_CONTROL_MODE): select.select_schema(
            ControlModeSelect, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:cog-transfer"
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    if CONF_CONTROL_MODE in config:
        s = await select.new_select(config[CONF_CONTROL_MODE], options=["follow_load", "plan"])
        await cg.register_component(s, config[CONF_CONTROL_MODE])
        await cg.register_parented(s, hub)
