import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_VEBUS_ID, VEBusComponent, vebus_ns

DEPENDENCIES = ["vebus"]

CONF_TX_ENABLE = "tx_enable"
CONF_ESS_DISABLE_CHARGE = "ess_disable_charge"
CONF_ESS_DISABLE_FEED_IN = "ess_disable_feed_in"

VEBusTxEnableSwitch = vebus_ns.class_(
    "VEBusTxEnableSwitch", switch.Switch, cg.Component, cg.Parented.template(VEBusComponent)
)
VEBusEssFlagSwitch = vebus_ns.class_(
    "VEBusEssFlagSwitch", switch.Switch, cg.Parented.template(VEBusComponent)
)

# Bit of the ESS flags word
FLAG_BITS = {CONF_ESS_DISABLE_CHARGE: 0, CONF_ESS_DISABLE_FEED_IN: 1}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_VEBUS_ID): cv.use_id(VEBusComponent),
        cv.Optional(CONF_TX_ENABLE): switch.switch_schema(
            VEBusTxEnableSwitch,
            default_restore_mode="RESTORE_DEFAULT_OFF",
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:upload-network",
        ).extend(cv.COMPONENT_SCHEMA),
        cv.Optional(CONF_ESS_DISABLE_CHARGE): switch.switch_schema(
            VEBusEssFlagSwitch,
            default_restore_mode="DISABLED",
            icon="mdi:battery-off",
        ),
        cv.Optional(CONF_ESS_DISABLE_FEED_IN): switch.switch_schema(
            VEBusEssFlagSwitch,
            default_restore_mode="DISABLED",
            icon="mdi:transmission-tower-off",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_VEBUS_ID])
    if conf := config.get(CONF_TX_ENABLE):
        sw = await switch.new_switch(conf)
        await cg.register_component(sw, conf)
        await cg.register_parented(sw, hub)
        cg.add(hub.set_tx_enable_switch(sw))
    for key, bit in FLAG_BITS.items():
        if conf := config.get(key):
            sw = await switch.new_switch(conf)
            await cg.register_parented(sw, hub)
            cg.add(sw.set_bit(bit))
            cg.add(getattr(hub, f"set_{key}_switch")(sw))
