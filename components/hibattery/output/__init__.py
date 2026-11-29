import esphome.codegen as cg
from esphome.components import output
import esphome.config_validation as cv
from esphome.const import CONF_ID

from .. import CONF_HIBATTERY_ID, HiBatteryHub, hibattery_ns

DEPENDENCIES = ["hibattery"]

HiBatteryOutput = hibattery_ns.class_("HiBatteryOutput", output.FloatOutput, cg.Component, cg.Parented.template(HiBatteryHub))
OutputKind = hibattery_ns.enum("OutputKind", True)

# config key -> OutputKind member
OUTPUTS = {
    "discharge_power": "DISCHARGE_POWER",
    "charge_power": "CHARGE_POWER",
    "max_output_power": "MAX_OUTPUT_POWER",
}

OUTPUT_SCHEMA = output.FLOAT_OUTPUT_SCHEMA.extend({cv.Required(CONF_ID): cv.declare_id(HiBatteryOutput)})

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_HIBATTERY_ID): cv.use_id(HiBatteryHub),
        **{cv.Optional(key): OUTPUT_SCHEMA for key in OUTPUTS},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_HIBATTERY_ID])
    for key, kind in OUTPUTS.items():
        if key in config:
            conf = config[key]
            var = cg.new_Pvariable(conf[CONF_ID])
            await cg.register_component(var, conf)
            await output.register_output(var, conf)
            await cg.register_parented(var, hub)
            cg.add(var.set_kind(getattr(OutputKind, kind)))
