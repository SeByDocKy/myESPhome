import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import CONF_ID, ENTITY_CATEGORY_CONFIG
from esphome.core import CORE

from .. import CONF_HIBATTERY_ID, CONF_NAME, CONF_TOU_PLANS, HiBatteryHub, hibattery_ns

DEPENDENCIES = ["hibattery"]

HiBatterySelect = hibattery_ns.class_("HiBatterySelect", select.Select, cg.Component, cg.Parented.template(HiBatteryHub))
SelectKind = hibattery_ns.enum("SelectKind", True)

CONF_EMS_MODE = "ems_mode"
CONF_TOU_PLAN = "tou_plan"
EMS_MODES = ["general", "mqtt_ctrl", "tou_plan"]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_HIBATTERY_ID): cv.use_id(HiBatteryHub),
        cv.Optional(CONF_EMS_MODE): select.select_schema(
            HiBatterySelect, icon="mdi:home-battery", entity_category=ENTITY_CATEGORY_CONFIG
        ),
        # Choosing a plan of `tou_plans:` sends it to the battery
        cv.Optional(CONF_TOU_PLAN): select.select_schema(
            HiBatterySelect, icon="mdi:calendar-multiple", entity_category=ENTITY_CATEGORY_CONFIG
        ),
    }
)


def _plan_names(hub_id):
    for hub in CORE.config.get("hibattery", []):
        if hub[CONF_ID].id == hub_id.id:
            return [plan[CONF_NAME] for plan in hub.get(CONF_TOU_PLANS, [])]
    return []


def _final_validate(config):
    import esphome.final_validate as fv

    if CONF_TOU_PLAN in config:
        hubs = fv.full_config.get().get("hibattery") or []
        hub = next((h for h in hubs if h[CONF_ID].id == config[CONF_HIBATTERY_ID].id), None)
        if hub is None or not hub.get(CONF_TOU_PLANS):
            raise cv.Invalid("`tou_plan` needs `tou_plans:` in the hibattery hub", path=[CONF_TOU_PLAN])
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    hub = await cg.get_variable(config[CONF_HIBATTERY_ID])
    for key, kind, options in (
        (CONF_EMS_MODE, "EMS_MODE", EMS_MODES),
        (CONF_TOU_PLAN, "TOU_PLAN", _plan_names(config[CONF_HIBATTERY_ID])),
    ):
        if key in config:
            var = await select.new_select(config[key], options=options)
            await cg.register_component(var, config[key])
            await cg.register_parented(var, hub)
            cg.add(var.set_kind(getattr(SelectKind, kind)))
            cg.add(hub.set_select(getattr(SelectKind, kind), var))
