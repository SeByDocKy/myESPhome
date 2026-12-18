import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import switch
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_SOLAR_FORECAST_ID, SolarForecastHub, solar_forecast_ns

CONF_AUTO_CALIBRATE = "auto_calibrate"
DEPENDENCIES = ["solar_forecast"]

AutoCalibrateSwitch = solar_forecast_ns.class_(
    "AutoCalibrateSwitch", switch.Switch, cg.Component, cg.Parented.template(SolarForecastHub)
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SOLAR_FORECAST_ID): cv.use_id(SolarForecastHub),
        cv.Optional(CONF_AUTO_CALIBRATE): switch.switch_schema(
            AutoCalibrateSwitch,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:tune-variant",
            default_restore_mode="RESTORE_DEFAULT_ON",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SOLAR_FORECAST_ID])
    if CONF_AUTO_CALIBRATE in config:
        s = await switch.new_switch(config[CONF_AUTO_CALIBRATE])
        await cg.register_component(s, config[CONF_AUTO_CALIBRATE])
        await cg.register_parented(s, hub)
