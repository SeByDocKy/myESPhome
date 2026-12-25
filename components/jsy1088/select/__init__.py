import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_JSY1088_ID, JSY1088_PLATFORM_SCHEMA, jsy1088_ns

DEPENDENCIES = ["jsy1088"]

Jsy1088Select = jsy1088_ns.class_("Jsy1088Select", select.Select)
CommSelect = jsy1088_ns.enum("CommSelect", True)

# Options in register value order
SELECTS = {
    "baud_rate": (CommSelect.BAUD_RATE, ["4800", "9600", "19200", "38400"], "mdi:speedometer"),
    "data_format": (CommSelect.DATA_FORMAT, ["8N1", "8E1", "8O1", "8N2"], "mdi:serial-port"),
}

CONFIG_SCHEMA = JSY1088_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): select.select_schema(Jsy1088Select, icon=icon, entity_category=ENTITY_CATEGORY_CONFIG)
        for key, (_, _, icon) in SELECTS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_JSY1088_ID])
    for key, (kind, options, _) in SELECTS.items():
        if conf := config.get(key):
            var = await select.new_select(conf, options=options)
            await cg.register_parented(var, hub)
            cg.add(var.set_type(kind))
            cg.add(hub.set_select(kind, var))
