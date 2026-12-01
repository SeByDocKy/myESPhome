"""Native ESPHome component for the Victron VE.Bus (MultiPlus / MultiPlus-II).

VE.Bus is RS485, 256000 baud 8N1. It is a proprietary, undocumented bus: Victron
only supports access through an MK3 interface or a GX device.

Phase 1 is strictly listen-only: it decodes the frames the inverter broadcasts and
never transmits.

Protocol references (no code copied):
  https://github.com/pv-baxi/esp32ess
  https://github.com/mkrasselt1/ve.bus-library
  https://github.com/GitNik1/VEBus
"""

from esphome import pins
import esphome.codegen as cg
from esphome.components.esp32 import include_builtin_idf_component
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_RX_PIN, CONF_TX_PIN

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["esp32"]
MULTI_CONF = False

vebus_ns = cg.esphome_ns.namespace("vebus")
VEBusComponent = vebus_ns.class_("VEBusComponent", cg.PollingComponent)

CONF_VEBUS_ID = "vebus_id"
CONF_FLOW_CONTROL_PIN = "flow_control_pin"
CONF_SHUTDOWN_PIN = "shutdown_pin"
CONF_POWER_PIN = "power_pin"
CONF_LISTEN_ONLY = "listen_only"
CONF_LOG_RAW_FRAMES = "log_raw_frames"
CONF_INVERT_DC_CURRENT = "invert_dc_current"


def _listen_only(value):
    value = cv.boolean(value)
    if not value:
        raise cv.Invalid("Transmission is not implemented yet: listen_only must be true")
    return value


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(VEBusComponent),
            cv.Required(CONF_TX_PIN): pins.internal_gpio_output_pin_number,
            cv.Required(CONF_RX_PIN): pins.internal_gpio_input_pin_number,
            cv.Optional(CONF_FLOW_CONTROL_PIN): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_SHUTDOWN_PIN): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_POWER_PIN): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_LISTEN_ONLY, default=True): _listen_only,
            cv.Optional(CONF_LOG_RAW_FRAMES, default=False): cv.boolean,
            cv.Optional(CONF_INVERT_DC_CURRENT, default=False): cv.boolean,
        }
    ).extend(cv.polling_component_schema("2s")),
    cv.only_on_esp32,
)


async def to_code(config):
    include_builtin_idf_component("esp_driver_uart")
    include_builtin_idf_component("esp_driver_gpio")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_tx_pin(config[CONF_TX_PIN]))
    cg.add(var.set_rx_pin(config[CONF_RX_PIN]))
    for key, setter in (
        (CONF_FLOW_CONTROL_PIN, var.set_flow_control_pin),
        (CONF_SHUTDOWN_PIN, var.set_shutdown_pin),
        (CONF_POWER_PIN, var.set_power_pin),
    ):
        if key in config:
            cg.add(setter(config[key]))
    cg.add(var.set_log_raw_frames(config[CONF_LOG_RAW_FRAMES]))
    cg.add(var.set_invert_dc_current(config[CONF_INVERT_DC_CURRENT]))
