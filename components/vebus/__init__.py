"""Native ESPHome component for the Victron VE.Bus (MultiPlus / MultiPlus-II).

VE.Bus is RS485, 256000 baud 8N1. It is a proprietary, undocumented bus: Victron
only supports access through an MK3 interface or a GX device.

By default (listen_only: true) it only decodes the frames the inverter broadcasts.
With listen_only: false it also reads values and sends commands.

The port is described by a regular "uart:" block, but the hub drives it from its own
task with the ESP-IDF driver, because the ESPHome loop is too slow for the transmit
slot. The bus is therefore reserved for this component.

Protocol references (no code copied):
  https://github.com/pv-baxi/esp32ess
  https://github.com/mkrasselt1/ve.bus-library
  https://github.com/GitNik1/VEBus
"""

from esphome import pins
import esphome.codegen as cg
from esphome.components import uart
from esphome.components.esp32 import include_builtin_idf_component
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_INVERTED,
    CONF_NUMBER,
    CONF_RX_BUFFER_SIZE,
    CONF_TX_PIN,
)
from esphome.core import CORE
import esphome.final_validate as fv

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["esp32", "uart"]
# One instance per VE.Bus, each one with its own uart and transceiver
MULTI_CONF = True

vebus_ns = cg.esphome_ns.namespace("vebus")
VEBusComponent = vebus_ns.class_("VEBusComponent", cg.PollingComponent)

CONF_VEBUS_ID = "vebus_id"
CONF_UART_ID = "uart_id"
CONF_FLOW_CONTROL_PIN = "flow_control_pin"
CONF_DEBUG = "debug"
MIN_RX_BUFFER_SIZE = 1024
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
            cv.GenerateID(CONF_UART_ID): cv.use_id(uart.IDFUARTComponent),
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


def _final_validate(config):
    listen_only = config[CONF_LISTEN_ONLY]
    full_config = fv.full_config.get()
    uart_id = config[CONF_UART_ID]
    hubs = full_config["vebus"]
    if sum(str(hub[CONF_UART_ID]) == str(uart_id) for hub in hubs) > 1:
        raise cv.Invalid(f"Each vebus needs its own uart: '{uart_id}' is used twice")
    uart.final_validate_device_schema(
        "vebus",
        baud_rate=256000,
        require_rx=True,
        require_tx=not listen_only,
        data_bits=8,
        parity="NONE",
        stop_bits=1,
    )(config)

    bus = full_config.get_config_for_path(full_config.get_path_for_id(uart_id)[:-1])
    if bus[CONF_RX_BUFFER_SIZE] < MIN_RX_BUFFER_SIZE:
        raise cv.Invalid(
            f"vebus needs rx_buffer_size of at least {MIN_RX_BUFFER_SIZE} on its uart"
        )
    if CONF_DEBUG in bus:
        raise cv.Invalid(
            "uart debug cannot be used on the vebus uart, use log_raw_frames instead"
        )
    for key in (CONF_TX_PIN, CONF_FLOW_CONTROL_PIN):
        if key in bus and bus[key][CONF_INVERTED]:
            raise cv.Invalid(f"vebus does not support an inverted {key}")
    # The uart is driven from the vebus task: nothing else may use it
    for domain, domain_config in full_config.items():
        if domain != "vebus" and uart.subtree_references_uart(domain_config, str(uart_id)):
            raise cv.Invalid(
                f"The uart of vebus is also used by '{domain}': vebus needs it for itself"
            )


FINAL_VALIDATE_SCHEMA = _final_validate


def _uart_pin(config, key):
    """GPIO number of a pin of the uart used by this hub, None if not declared."""
    for bus in CORE.config["uart"]:
        if bus[CONF_ID].id == config[CONF_UART_ID].id and key in bus:
            return bus[key][CONF_NUMBER]
    return None


async def to_code(config):
    include_builtin_idf_component("esp_driver_uart")
    include_builtin_idf_component("esp_driver_gpio")
    include_builtin_idf_component("esp_timer")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_uart(await cg.get_variable(config[CONF_UART_ID])))
    # Listen-only: these pins are taken back from the UART and held at their idle level
    for key, setter in (
        (CONF_TX_PIN, var.set_tx_pin),
        (CONF_FLOW_CONTROL_PIN, var.set_flow_control_pin),
    ):
        if (number := _uart_pin(config, key)) is not None:
            cg.add(setter(number))
    for key, setter in (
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
