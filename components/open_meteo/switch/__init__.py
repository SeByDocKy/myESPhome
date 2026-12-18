import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import switch
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_OPEN_METEO_ID, OpenMeteoComponent, open_meteo_ns

CONF_AUTO_CALIBRATE = "auto_calibrate"
DEPENDENCIES = ["open_meteo"]

AutoCalibrateSwitch = open_meteo_ns.class_(
    "AutoCalibrateSwitch", switch.Switch, cg.Component, cg.Parented.template(OpenMeteoComponent)
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_OPEN_METEO_ID): cv.use_id(OpenMeteoComponent),
        cv.Optional(CONF_AUTO_CALIBRATE): switch.switch_schema(
            AutoCalibrateSwitch,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:tune-variant",
            default_restore_mode="RESTORE_DEFAULT_ON",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OPEN_METEO_ID])
    if CONF_AUTO_CALIBRATE in config:
        s = await switch.new_switch(config[CONF_AUTO_CALIBRATE])
        await cg.register_component(s, config[CONF_AUTO_CALIBRATE])
        await cg.register_parented(s, hub)
