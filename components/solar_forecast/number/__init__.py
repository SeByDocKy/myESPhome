import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import number
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_SOLAR_FORECAST_ID, SolarForecastHub, solar_forecast_ns

CONF_EFFICIENCY = "efficiency"
DEPENDENCIES = ["solar_forecast"]

EfficiencyNumber = solar_forecast_ns.class_(
    "EfficiencyNumber", number.Number, cg.Component, cg.Parented.template(SolarForecastHub)
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SOLAR_FORECAST_ID): cv.use_id(SolarForecastHub),
        cv.Optional(CONF_EFFICIENCY): number.number_schema(
            EfficiencyNumber, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:solar-panel-large"
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SOLAR_FORECAST_ID])
    if CONF_EFFICIENCY in config:
        n = await number.new_number(config[CONF_EFFICIENCY], min_value=0.5, max_value=1.2, step=0.01)
        await cg.register_component(n, config[CONF_EFFICIENCY])
        await cg.register_parented(n, hub)
