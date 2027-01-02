"""Native ESPHome component for SAMDUO plug & play batteries (SAMDUO Open API V1.0).

The hub only talks to a `uart` bus: a hardware UART (RS485, `framing: rs485`) or ESPHome's
`tcp_uart` (TCP port 3335, `framing: json`).
Behavioural reference: https://github.com/StekkerDeal/samduo-local
"""

import esphome.codegen as cg
from esphome.components import uart
import esphome.config_validation as cv
from esphome.const import CONF_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["json"]
MULTI_CONF = True

samduo_ns = cg.esphome_ns.namespace("samduo")
SamduoComponent = samduo_ns.class_("SamduoComponent", cg.PollingComponent, uart.UARTDevice)
Framing = samduo_ns.enum("Framing")

CONF_SAMDUO_ID = "samduo_id"
CONF_FRAMING = "framing"
CONF_SOURCE_ID = "source_id"
CONF_SN = "sn"
CONF_MAX_CHARGE_POWER = "max_charge_power"
CONF_MAX_DISCHARGE_POWER = "max_discharge_power"
CONF_CONTROL_TIMEOUT = "control_timeout"
CONF_KEEPALIVE_INTERVAL = "keepalive_interval"
# Named "poll_interval" (not "update_interval") to match this author's other components.
CONF_POLL_INTERVAL = "poll_interval"

FRAMINGS = {"json": Framing.FRAMING_JSON, "rs485": Framing.FRAMING_RS485}


def _validate_timing(config):
    if config[CONF_KEEPALIVE_INTERVAL] >= config[CONF_CONTROL_TIMEOUT]:
        raise cv.Invalid(f"'{CONF_KEEPALIVE_INTERVAL}' must be shorter than '{CONF_CONTROL_TIMEOUT}'")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(SamduoComponent),
            cv.Required(CONF_FRAMING): cv.enum(FRAMINGS, lower=True),
            cv.Optional(CONF_SOURCE_ID, default=2): cv.hex_uint8_t,
            cv.Optional(CONF_SN): cv.All(cv.string_strict, cv.Length(max=32)),
            # 800 W is the usual plug & play grid limit; 2600 W is the rating of the Nex E6000.
            cv.Optional(CONF_MAX_CHARGE_POWER, default=800): cv.int_range(min=0, max=2600),
            cv.Optional(CONF_MAX_DISCHARGE_POWER, default=800): cv.int_range(min=0, max=2600),
            cv.Optional(CONF_CONTROL_TIMEOUT, default="90s"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(seconds=10), max=cv.TimePeriod(seconds=3600)),
            ),
            cv.Optional(CONF_KEEPALIVE_INTERVAL, default="30s"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_POLL_INTERVAL, default="5s"): cv.update_interval,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA),
    _validate_timing,
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema("samduo", require_tx=True, require_rx=True)

# Every platform block may declare `samduo_id:` (optional when there is a single hub)
SAMDUO_PLATFORM_SCHEMA = cv.Schema({cv.GenerateID(CONF_SAMDUO_ID): cv.use_id(SamduoComponent)})


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    cg.add(var.set_update_interval(config[CONF_POLL_INTERVAL]))
    cg.add(var.set_framing(config[CONF_FRAMING]))
    cg.add(var.set_source_id(config[CONF_SOURCE_ID]))
    if CONF_SN in config:
        cg.add(var.set_serial(config[CONF_SN]))
    cg.add(var.set_max_charge_power(config[CONF_MAX_CHARGE_POWER]))
    cg.add(var.set_max_discharge_power(config[CONF_MAX_DISCHARGE_POWER]))
    cg.add(var.set_control_timeout(config[CONF_CONTROL_TIMEOUT]))
    cg.add(var.set_keepalive_interval(config[CONF_KEEPALIVE_INTERVAL]))
