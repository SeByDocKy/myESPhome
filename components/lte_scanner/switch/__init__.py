import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv

from .. import CONF_LTE_SCANNER_ID, LteScanner, lte_scanner_ns

DEPENDENCIES = ["lte_scanner"]

CONF_SCANNING = "scanning"

ScanningSwitch = lte_scanner_ns.class_("ScanningSwitch", switch.Switch, cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LTE_SCANNER_ID): cv.use_id(LteScanner),
        cv.Optional(CONF_SCANNING): switch.switch_schema(
            ScanningSwitch, icon="mdi:radar", default_restore_mode="RESTORE_DEFAULT_ON"
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    if conf := config.get(CONF_SCANNING):
        var = await switch.new_switch(conf)
        await cg.register_component(var, conf)
        await cg.register_parented(var, config[CONF_LTE_SCANNER_ID])
