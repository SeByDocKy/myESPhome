import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_BATTERY_PLANNER_ID, BatteryPlanner, battery_planner_ns

DEPENDENCIES = ["battery_planner"]

CONF_TERMINAL_VALUE = "terminal_value"
CONF_WEAR_COST = "wear_cost"
CONF_SOC_MIN = "soc_min"
CONF_SOC_MAX = "soc_max"

PlannerNumber = battery_planner_ns.class_(
    "PlannerNumber", number.Number, cg.Component, cg.Parented.template(BatteryPlanner)
)
NumberKind = battery_planner_ns.enum("NumberKind", is_class=True)

# key: (kind, min, max, step, unit, icon)
_NUMBERS = {
    CONF_TERMINAL_VALUE: ("TERMINAL_VALUE", 0.0, 0.5, 0.005, "EUR/kWh", "mdi:battery-plus"),
    CONF_WEAR_COST: ("WEAR_COST", 0.0, 0.2, 0.005, "EUR/kWh", "mdi:battery-sync-outline"),
    CONF_SOC_MIN: ("SOC_MIN", 0, 50, 1, "%", "mdi:battery-low"),
    CONF_SOC_MAX: ("SOC_MAX", 50, 100, 1, "%", "mdi:battery-high"),
}


def _schema(unit, icon):
    return number.number_schema(
        PlannerNumber, unit_of_measurement=unit, entity_category=ENTITY_CATEGORY_CONFIG, icon=icon
    ).extend(cv.COMPONENT_SCHEMA)


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BATTERY_PLANNER_ID): cv.use_id(BatteryPlanner),
        **{cv.Optional(key): _schema(unit, icon) for key, (_, _, _, _, unit, icon) in _NUMBERS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    for key, (kind, lo, hi, step, _, _) in _NUMBERS.items():
        if key in config:
            n = await number.new_number(config[key], min_value=lo, max_value=hi, step=step)
            await cg.register_component(n, config[key])
            await cg.register_parented(n, hub)
            cg.add(n.set_kind(getattr(NumberKind, kind)))
