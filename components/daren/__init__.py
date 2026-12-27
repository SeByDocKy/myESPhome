"""RS485 bus for Daren / BASEN BMS (YD/T1363.3 style ASCII protocol, not Modbus).

The hub owns the UART and serializes the requests of the `daren_bms` packs.
"""

from esphome import pins
import esphome.codegen as cg
from esphome.components import uart
import esphome.config_validation as cv
from esphome.const import CONF_FLOW_CONTROL_PIN, CONF_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["uart"]
MULTI_CONF = True

CONF_DAREN_ID = "daren_id"
CONF_RESPONSE_TIMEOUT = "response_timeout"

daren_ns = cg.esphome_ns.namespace("daren")
DarenHub = daren_ns.class_("DarenHub", cg.Component, uart.UARTDevice)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(DarenHub),
            # Only for transceivers with DE/RE pins.
            cv.Optional(CONF_FLOW_CONTROL_PIN): pins.gpio_output_pin_schema,
            cv.Optional(CONF_RESPONSE_TIMEOUT, default="500ms"): cv.positive_time_period_milliseconds,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema("daren", require_tx=True, require_rx=True)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    if pin_config := config.get(CONF_FLOW_CONTROL_PIN):
        pin = await cg.gpio_pin_expression(pin_config)
        cg.add(var.set_flow_control_pin(pin))
    cg.add(var.set_response_timeout(config[CONF_RESPONSE_TIMEOUT]))
