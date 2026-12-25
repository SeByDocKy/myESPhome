"""JSY1088 single-phase 2-channel DIN rail energy meter (Modbus RTU, RS485).

Native ESPHome component: a hub (`jsy1088:`) plus the sensor / text_sensor / binary_sensor / number / switch /
select / button platforms. The hub sits on top of two ESPHome `modbus_controller`s declared in the YAML:
a fast one (`modbus_controller_id`) for the measurements 0x0040-0x0057 and a slow one
(`slow_modbus_controller_id`) for the system registers 0x0000-0x0004 and the settings 0x0021-0x0034.
"""

import esphome.codegen as cg
from esphome.components.modbus_controller import CONF_MODBUS_CONTROLLER_ID, ModbusController
import esphome.config_validation as cv
from esphome.const import CONF_ID

CODEOWNERS = ["@SeByDocKy"]
AUTO_LOAD = ["modbus_controller"]
DEPENDENCIES = ["modbus_controller"]
MULTI_CONF = True

jsy1088_ns = cg.esphome_ns.namespace("jsy1088")
Jsy1088Hub = jsy1088_ns.class_("Jsy1088Hub", cg.Component)

CONF_JSY1088_ID = "jsy1088_id"
CONF_SLOW_MODBUS_CONTROLLER_ID = "slow_modbus_controller_id"

CHANNELS = (1, 2)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(Jsy1088Hub),
        cv.Required(CONF_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
        cv.Optional(CONF_SLOW_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
    }
)

# Every platform block may declare `jsy1088_id:` (optional when there is a single hub)
JSY1088_PLATFORM_SCHEMA = cv.Schema({cv.GenerateID(CONF_JSY1088_ID): cv.use_id(Jsy1088Hub)})


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_controller(await cg.get_variable(config[CONF_MODBUS_CONTROLLER_ID])))
    if CONF_SLOW_MODBUS_CONTROLLER_ID in config:
        cg.add(var.set_slow_controller(await cg.get_variable(config[CONF_SLOW_MODBUS_CONTROLLER_ID])))
