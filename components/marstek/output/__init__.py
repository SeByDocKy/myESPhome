import esphome.codegen as cg
from esphome.components import output
import esphome.config_validation as cv
from esphome.const import CONF_ID

from .. import CONF_MARSTEK_ID, MARSTEK_PLATFORM_SCHEMA, MarstekHub, marstek_ns

DEPENDENCIES = ["marstek"]

MarstekChargeOutput = marstek_ns.class_("MarstekChargeOutput", output.FloatOutput, cg.Parented.template(MarstekHub))
MarstekDischargeOutput = marstek_ns.class_(
    "MarstekDischargeOutput", output.FloatOutput, cg.Parented.template(MarstekHub)
)

CONF_CHARGE_POWER = "charge_power"
CONF_DISCHARGE_POWER = "discharge_power"

# 0.0 .. 1.0 maps to 0 .. max_charge_power / max_discharge_power of the hub. The request applied is
# (discharge - charge), through the force mode (42010) and power (42020 / 42021) registers.
OUTPUTS = [
    (CONF_CHARGE_POWER, MarstekChargeOutput),
    (CONF_DISCHARGE_POWER, MarstekDischargeOutput),
]

CONFIG_SCHEMA = MARSTEK_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): output.FLOAT_OUTPUT_SCHEMA.extend({cv.GenerateID(): cv.declare_id(cls)})
        for key, cls in OUTPUTS
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_MARSTEK_ID])
    for key, _cls in OUTPUTS:
        if key in config:
            conf = config[key]
            var = cg.new_Pvariable(conf[CONF_ID])
            await output.register_output(var, conf)
            await cg.register_parented(var, hub)
            cg.add(hub.enable_power_control())
