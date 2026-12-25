import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CHANNELS, CONF_JSY1088_ID, JSY1088_PLATFORM_SCHEMA, jsy1088_ns

DEPENDENCIES = ["jsy1088"]

ResetEnergyButton = jsy1088_ns.class_("Jsy1088ResetEnergyButton", button.Button)
RefreshButton = jsy1088_ns.class_("Jsy1088RefreshButton", button.Button)

CONF_RESET_ENERGY = "reset_energy"
CONF_REFRESH = "refresh"

CONFIG_SCHEMA = JSY1088_PLATFORM_SCHEMA.extend(
    {
        **{
            cv.Optional(f"{CONF_RESET_ENERGY}{ch}"): button.button_schema(
                ResetEnergyButton, icon="mdi:counter", entity_category=ENTITY_CATEGORY_CONFIG
            )
            for ch in CHANNELS
        },
        cv.Optional(CONF_REFRESH): button.button_schema(RefreshButton, icon="mdi:refresh"),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_JSY1088_ID])
    for ch in CHANNELS:
        if conf := config.get(f"{CONF_RESET_ENERGY}{ch}"):
            var = await button.new_button(conf)
            await cg.register_parented(var, hub)
            cg.add(var.set_channel(ch - 1))
    if conf := config.get(CONF_REFRESH):
        var = await button.new_button(conf)
        await cg.register_parented(var, hub)
