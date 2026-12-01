import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv

from .. import CONF_OHMPILOT_ID, OHMPILOT_PLATFORM_SCHEMA, ohmpilot_ns

DEPENDENCIES = ["ohmpilot"]

CONF_CONTROL = "control"

ControlSwitch = ohmpilot_ns.class_("ControlSwitch", switch.Switch, cg.Component)

CONFIG_SCHEMA = OHMPILOT_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(CONF_CONTROL): switch.switch_schema(
            ControlSwitch,
            icon="mdi:remote",
            default_restore_mode="RESTORE_DEFAULT_ON",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OHMPILOT_ID])
    if conf := config.get(CONF_CONTROL):
        var = await switch.new_switch(conf)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)
