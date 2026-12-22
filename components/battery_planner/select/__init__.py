import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import select, switch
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
CONF_CHOOSE_TARIFICATION = "choose_tarification"
CONF_FLAT_PROFILE = "flat_profile"
CONF_OFFPEAK_PROFILE = "offpeak_profile"
CONF_TEMPO_SWITCH = "tempo_switch"

ControlModeSelect = battery_planner_ns.class_(
    "ControlModeSelect", select.Select, cg.Component, cg.Parented.template(BatteryPlanner)
)
PriceProfileSelect = battery_planner_ns.class_(
    "PriceProfileSelect", select.Select, cg.Component, cg.Parented.template(BatteryPlanner)
)
TariffSelect = battery_planner_ns.class_(
    "TariffSelect", select.Select, cg.Component, cg.Parented.template(BatteryPlanner)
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
        cv.Optional(CONF_CHOOSE_TARIFICATION): select.select_schema(
            TariffSelect, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:currency-eur"
        )
        .extend(cv.COMPONENT_SCHEMA)
        .extend(
            {
                cv.Required(CONF_FLAT_PROFILE): cv.string_strict,
                cv.Required(CONF_OFFPEAK_PROFILE): cv.string_strict,
                cv.Optional(CONF_TEMPO_SWITCH): cv.use_id(switch.Switch),
            }
        ),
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
    if CONF_CHOOSE_TARIFICATION in config:
        ids = _profile_ids(fv.full_config.get())
        if not ids:
            raise cv.Invalid("choose_tarification needs a price_schedule in battery_planner")
        for key in (CONF_FLAT_PROFILE, CONF_OFFPEAK_PROFILE):
            if config[CONF_CHOOSE_TARIFICATION][key] not in ids:
                raise cv.Invalid(
                    f"choose_tarification.{key}: '{config[CONF_CHOOSE_TARIFICATION][key]}' is not a profile of "
                    f"price_schedule (available: {', '.join(ids)})"
                )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    if CONF_CONTROL_MODE in config:
        s = await select.new_select(config[CONF_CONTROL_MODE], options=["follow_load", "plan", "self_consumption"])
        await cg.register_component(s, config[CONF_CONTROL_MODE])
        await cg.register_parented(s, hub)
    if CONF_CHOOSE_TARIFICATION in config:
        conf = config[CONF_CHOOSE_TARIFICATION]
        options = ["flat", "offpeak"] + (["tempo"] if CONF_TEMPO_SWITCH in conf else [])
        s = await select.new_select(conf, options=options)
        await cg.register_component(s, conf)
        await cg.register_parented(s, hub)
        cg.add(s.set_profiles(conf[CONF_FLAT_PROFILE], conf[CONF_OFFPEAK_PROFILE]))
        if CONF_TEMPO_SWITCH in conf:
            cg.add(s.set_tempo_switch(await cg.get_variable(conf[CONF_TEMPO_SWITCH])))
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
