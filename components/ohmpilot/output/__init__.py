import esphome.codegen as cg
from esphome.components import output
import esphome.config_validation as cv
from esphome.const import CONF_ID

from .. import CONF_OHMPILOT_ID, OHMPILOT_PLATFORM_SCHEMA, ohmpilot_ns

DEPENDENCIES = ["ohmpilot"]

OhmpilotOutput = ohmpilot_ns.class_("OhmpilotOutput", output.FloatOutput, cg.Component)

CONFIG_SCHEMA = output.FLOAT_OUTPUT_SCHEMA.extend(OHMPILOT_PLATFORM_SCHEMA).extend(
    {cv.Required(CONF_ID): cv.declare_id(OhmpilotOutput)}
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await output.register_output(var, config)
    await cg.register_parented(var, config[CONF_OHMPILOT_ID])
