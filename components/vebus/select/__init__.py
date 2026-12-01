import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import CONF_MODE

from .. import CONF_VEBUS_ID, VEBusComponent, vebus_ns

DEPENDENCIES = ["vebus"]

# Same order as MODE_NAMES in vebus.cpp
MODES = ["on", "charger_only", "inverter_only", "off"]

VEBusModeSelect = vebus_ns.class_(
    "VEBusModeSelect", select.Select, cg.Parented.template(VEBusComponent)
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_VEBUS_ID): cv.use_id(VEBusComponent),
        cv.Optional(CONF_MODE): select.select_schema(VEBusModeSelect, icon="mdi:power-settings"),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_VEBUS_ID])
    if conf := config.get(CONF_MODE):
        sel = await select.new_select(conf, options=MODES)
        await cg.register_parented(sel, hub)
        cg.add(hub.set_mode_select(sel))
