"""Native ESPHome component for the Victron VE.Bus (MultiPlus / MultiPlus-II).

VE.Bus is RS485, 256000 baud 8N1. It is a proprietary, undocumented bus: Victron
only supports access through an MK3 interface or a GX device.

By default (listen_only: true) it only decodes the frames the inverter broadcasts.
With listen_only: false it also reads values and sends commands.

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
CONF_TX_DELAY = "tx_delay"
CONF_ESS_SETPOINT_TIMEOUT = "ess_setpoint_timeout"
CONF_INVERT_ESS_SETPOINT = "invert_ess_setpoint"


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(VEBusComponent),
            cv.Required(CONF_TX_PIN): pins.internal_gpio_output_pin_number,
            cv.Required(CONF_RX_PIN): pins.internal_gpio_input_pin_number,
            cv.Optional(CONF_FLOW_CONTROL_PIN): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_SHUTDOWN_PIN): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_POWER_PIN): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_LISTEN_ONLY, default=True): cv.boolean,
            cv.Optional(CONF_TX_DELAY, default="8ms"): cv.All(
                cv.positive_time_period_microseconds,
                cv.Range(max=cv.TimePeriod(microseconds=15000)),
            ),
            cv.Optional(
                CONF_ESS_SETPOINT_TIMEOUT, default="60s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_INVERT_ESS_SETPOINT, default=False): cv.boolean,
            cv.Optional(CONF_LOG_RAW_FRAMES, default=False): cv.boolean,
            cv.Optional(CONF_INVERT_DC_CURRENT, default=False): cv.boolean,
        }
    ).extend(cv.polling_component_schema("2s")),
    cv.only_on_esp32,
)


async def to_code(config):
    include_builtin_idf_component("esp_driver_uart")
    include_builtin_idf_component("esp_driver_gpio")
    include_builtin_idf_component("esp_timer")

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
    cg.add(var.set_listen_only(config[CONF_LISTEN_ONLY]))
    cg.add(var.set_tx_delay_us(config[CONF_TX_DELAY].total_microseconds))
    cg.add(var.set_ess_timeout_ms(config[CONF_ESS_SETPOINT_TIMEOUT].total_milliseconds))
    cg.add(var.set_invert_ess_setpoint(config[CONF_INVERT_ESS_SETPOINT]))
