import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_SMARTSOLAR_ID, SmartSolar, smartsolar_ns

DEPENDENCIES = ["smartsolar"]

SmartSolarSelect = smartsolar_ns.class_(
    "SmartSolarSelect", select.Select, cg.Parented.template(SmartSolar)
)

CONF_TYPES = "types"

# key -> (SelectKind value, schema). The numeric kinds mirror the C++ enum SelectKind in smartsolar.h.
SELECTS = {
    "battery_type": (0, dict(entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:car-battery")),
}


def _types(value):
    # option name -> value of register 0xEDF1. Only 255 (= user defined) is defined by Victron's register document;
    # the predefined types are charger specific ("refer to the charger manual"), so they are yours to list.
    value = cv.Schema({cv.string_strict: cv.int_range(min=0, max=255)})(value)
    if not value:
        raise cv.Invalid("types must contain at least one entry")
    if len(set(value.values())) != len(value):
        raise cv.Invalid("two options of `types` have the same register value")
    return value


def _select_schema(cls, **kwargs):
    return select.select_schema(cls, **kwargs).extend(
        {cv.Optional(CONF_TYPES, default={"User defined": 255}): _types}
    )


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SMARTSOLAR_ID): cv.use_id(SmartSolar),
        **{cv.Optional(key): _select_schema(SmartSolarSelect, **kwargs) for key, (_, kwargs) in SELECTS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SMARTSOLAR_ID])
    for key, (kind, _) in SELECTS.items():
        if key in config:
            conf = config[key]
            types = conf[CONF_TYPES]
            var = await select.new_select(conf, options=list(types.keys()))
            await cg.register_parented(var, config[CONF_SMARTSOLAR_ID])
            cg.add(var.set_kind(kind))
            for value in types.values():
                cg.add(var.add_value(value))
            cg.add(hub.register_select(var))
