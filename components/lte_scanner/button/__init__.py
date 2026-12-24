import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv

from .. import CONF_LTE_SCANNER_ID, LteScanner, lte_scanner_ns

DEPENDENCIES = ["lte_scanner"]

CONF_RESCAN = "rescan"

RescanButton = lte_scanner_ns.class_("RescanButton", button.Button)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LTE_SCANNER_ID): cv.use_id(LteScanner),
        cv.Optional(CONF_RESCAN): button.button_schema(RescanButton, icon="mdi:refresh"),
    }
)


async def to_code(config):
    if conf := config.get(CONF_RESCAN):
        var = await button.new_button(conf)
        await cg.register_parented(var, config[CONF_LTE_SCANNER_ID])
