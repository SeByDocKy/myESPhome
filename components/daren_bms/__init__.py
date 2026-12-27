"""One Daren / BASEN battery pack on a `daren` bus (read only)."""

import esphome.codegen as cg
from esphome.components import daren
import esphome.config_validation as cv
from esphome.const import CONF_ADDRESS, CONF_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["daren"]
MULTI_CONF = True

CONF_DAREN_BMS_ID = "daren_bms_id"
CONF_SLOW_UPDATE_INTERVAL = "slow_update_interval"
CONF_SWAP_MOSFET_BITS = "swap_mosfet_bits"

daren_bms_ns = cg.esphome_ns.namespace("daren_bms")
DarenBMS = daren_bms_ns.class_("DarenBMS", cg.PollingComponent)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(DarenBMS),
        cv.GenerateID(daren.CONF_DAREN_ID): cv.use_id(daren.DarenHub),
        # Set by the DIP switches of the pack.
        cv.Optional(CONF_ADDRESS, default=1): cv.int_range(min=0, max=15),
        cv.Optional(CONF_SLOW_UPDATE_INTERVAL, default="60s"): cv.positive_time_period_milliseconds,
        # The BASEN document says FET status bit0 = discharge, bit1 = charge; the
        # dbus-serialbattery driver reads them the other way round.
        cv.Optional(CONF_SWAP_MOSFET_BITS, default=False): cv.boolean,
    }
).extend(cv.polling_component_schema("5s"))

DAREN_BMS_PLATFORM_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DAREN_BMS_ID): cv.use_id(DarenBMS),
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    hub = await cg.get_variable(config[daren.CONF_DAREN_ID])
    cg.add(var.set_parent(hub))
    cg.add(hub.register_client(var))
    cg.add(var.set_address(config[CONF_ADDRESS]))
    cg.add(var.set_slow_update_interval(config[CONF_SLOW_UPDATE_INTERVAL]))
    cg.add(var.set_swap_mosfet_bits(config[CONF_SWAP_MOSFET_BITS]))
