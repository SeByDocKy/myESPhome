import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_BATTERY_PLANNER_ID, BatteryPlanner, battery_planner_ns

DEPENDENCIES = ["battery_planner"]

CONF_ENABLED = "enabled"
CONF_ALLOW_GRID_CHARGE = "allow_grid_charge"

PlannerSwitch = battery_planner_ns.class_(
    "PlannerSwitch", switch.Switch, cg.Component, cg.Parented.template(BatteryPlanner)
)
SwitchKind = battery_planner_ns.enum("SwitchKind", is_class=True)

# key: (kind, default restore mode, icon)
_SWITCHES = {
    CONF_ENABLED: ("ENABLED", "RESTORE_DEFAULT_ON", "mdi:power"),
    CONF_ALLOW_GRID_CHARGE: ("ALLOW_GRID_CHARGE", "RESTORE_DEFAULT_OFF", "mdi:transmission-tower-import"),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BATTERY_PLANNER_ID): cv.use_id(BatteryPlanner),
        **{
            cv.Optional(key): switch.switch_schema(
                PlannerSwitch, entity_category=ENTITY_CATEGORY_CONFIG, icon=icon, default_restore_mode=mode
            )
            for key, (_, mode, icon) in _SWITCHES.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    for key, (kind, _, _) in _SWITCHES.items():
        if key in config:
            s = await switch.new_switch(config[key])
            await cg.register_component(s, config[key])
            await cg.register_parented(s, hub)
            cg.add(s.set_kind(getattr(SwitchKind, kind)))
