import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_SOLAR_FORECAST_ID, SolarForecastHub

CONF_STATUS = "status"
CONF_ACTIVE_PROVIDER = "active_provider"
DEPENDENCIES = ["solar_forecast"]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SOLAR_FORECAST_ID): cv.use_id(SolarForecastHub),
        cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:cloud-sync"
        ),
        cv.Optional(CONF_ACTIVE_PROVIDER): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:source-branch"
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SOLAR_FORECAST_ID])
    if CONF_STATUS in config:
        t = await text_sensor.new_text_sensor(config[CONF_STATUS])
        cg.add(hub.set_status_text_sensor(t))
    if CONF_ACTIVE_PROVIDER in config:
        t = await text_sensor.new_text_sensor(config[CONF_ACTIVE_PROVIDER])
        cg.add(hub.set_active_provider_text_sensor(t))
