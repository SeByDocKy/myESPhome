import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import select
from esphome.const import ENTITY_CATEGORY_CONFIG
from esphome.core import CORE

from .. import (
    CONF_BATTERY_PLANNER_ID,
    CONF_ID_NAME,
    CONF_PRICE_SCHEDULE,
    BatteryPlanner,
    battery_planner_ns,
)

DEPENDENCIES = ["battery_planner"]

CONF_CONTROL_MODE = "control_mode"
CONF_PRICE_PROFILE = "price_profile"
CONF_PRICE_PROFILE_NEXT = "price_profile_next"

ControlModeSelect = battery_planner_ns.class_(
    "ControlModeSelect", select.Select, cg.Component, cg.Parented.template(BatteryPlanner)
)
PriceProfileSelect = battery_planner_ns.class_(
    "PriceProfileSelect", select.Select, cg.Component, cg.Parented.template(BatteryPlanner)
)
ProfileKind = battery_planner_ns.enum("ProfileKind", is_class=True)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BATTERY_PLANNER_ID): cv.use_id(BatteryPlanner),
        cv.Optional(CONF_CONTROL_MODE): select.select_schema(
            ControlModeSelect, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:cog-transfer"
        ).extend(cv.COMPONENT_SCHEMA),
        cv.Optional(CONF_PRICE_PROFILE): select.select_schema(
            PriceProfileSelect, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:cash-clock"
        ).extend(cv.COMPONENT_SCHEMA),
        cv.Optional(CONF_PRICE_PROFILE_NEXT): select.select_schema(
            PriceProfileSelect, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:cash-fast"
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


def _profile_ids(full):
    """Ids of the price profiles defined in the battery_planner hub (full = the whole validated config)."""
    conf = full.get("battery_planner")
    if isinstance(conf, list):
        conf = conf[0] if conf else None
    return [p[CONF_ID_NAME] for p in (conf or {}).get(CONF_PRICE_SCHEDULE, [])]


def _final_validate(config):
    if CONF_PRICE_PROFILE in config or CONF_PRICE_PROFILE_NEXT in config:
        if not _profile_ids(fv.full_config.get()):
            raise cv.Invalid("price_profile / price_profile_next need a price_schedule in battery_planner")
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    if CONF_CONTROL_MODE in config:
        s = await select.new_select(config[CONF_CONTROL_MODE], options=["follow_load", "plan", "self_consumption"])
        await cg.register_component(s, config[CONF_CONTROL_MODE])
        await cg.register_parented(s, hub)
    ids = None
    for key, kind, setter in (
        (CONF_PRICE_PROFILE, "NOW", "set_profile_now_select"),
        (CONF_PRICE_PROFILE_NEXT, "NEXT", "set_profile_next_select"),
    ):
        if key in config:
            if ids is None:
                ids = _profile_ids(CORE.config)
            s = await select.new_select(config[key], options=ids)
            await cg.register_component(s, config[key])
            await cg.register_parented(s, hub)
            cg.add(s.set_kind(getattr(ProfileKind, kind)))
            cg.add(getattr(hub, setter)(s))
