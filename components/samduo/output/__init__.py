import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import output
from esphome.const import CONF_ID

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA, samduo_ns

DEPENDENCIES = ["samduo"]

SamduoChargeOutput = samduo_ns.class_("SamduoChargeOutput", output.FloatOutput)
SamduoDischargeOutput = samduo_ns.class_("SamduoDischargeOutput", output.FloatOutput)

# 0.0 .. 1.0 maps to 0 .. max charge / discharge power.
OUTPUTS = [("charge_power", SamduoChargeOutput), ("discharge_power", SamduoDischargeOutput)]

CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): output.FLOAT_OUTPUT_SCHEMA.extend({cv.GenerateID(): cv.declare_id(cls)})
        for key, cls in OUTPUTS
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    for key, _cls in OUTPUTS:
        if key in config:
            conf = config[key]
            var = cg.new_Pvariable(conf[CONF_ID])
            await output.register_output(var, conf)
            await cg.register_parented(var, hub)
