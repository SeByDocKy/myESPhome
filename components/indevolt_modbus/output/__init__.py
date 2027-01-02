import esphome.codegen as cg
from esphome.components import output
import esphome.config_validation as cv
from esphome.const import CONF_ID

from .. import CONF_INDEVOLT_MODBUS_ID, INDEVOLT_MODBUS_PLATFORM_SCHEMA, IndevoltModbusHub, indevolt_modbus_ns

DEPENDENCIES = ["indevolt_modbus"]

IndevoltModbusChargeOutput = indevolt_modbus_ns.class_(
    "IndevoltModbusChargeOutput", output.FloatOutput, cg.Parented.template(IndevoltModbusHub)
)
IndevoltModbusDischargeOutput = indevolt_modbus_ns.class_(
    "IndevoltModbusDischargeOutput", output.FloatOutput, cg.Parented.template(IndevoltModbusHub)
)

CONF_CHARGE_POWER = "charge_power"
CONF_DISCHARGE_POWER = "discharge_power"

# 0.0 .. 1.0 maps to 0 .. max_charge_power / max_discharge_power of the hub. The request applied is
# (discharge - charge), through the real-time control registers (1150 order, 1151 power, 1152 end SOC).
OUTPUTS = [
    (CONF_CHARGE_POWER, IndevoltModbusChargeOutput),
    (CONF_DISCHARGE_POWER, IndevoltModbusDischargeOutput),
]

CONFIG_SCHEMA = INDEVOLT_MODBUS_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): output.FLOAT_OUTPUT_SCHEMA.extend({cv.GenerateID(): cv.declare_id(cls)})
        for key, cls in OUTPUTS
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_INDEVOLT_MODBUS_ID])
    for key, _cls in OUTPUTS:
        if key in config:
            conf = config[key]
            var = cg.new_Pvariable(conf[CONF_ID])
            await output.register_output(var, conf)
            await cg.register_parented(var, hub)
            cg.add(hub.enable_power_control())
