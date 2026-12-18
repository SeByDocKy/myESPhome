import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import binary_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_OPEN_METEO_ID, OpenMeteoComponent

CONF_FORECAST_VALID = "forecast_valid"
DEPENDENCIES = ["open_meteo"]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_OPEN_METEO_ID): cv.use_id(OpenMeteoComponent),
        cv.Optional(CONF_FORECAST_VALID): binary_sensor.binary_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:check-circle-outline"
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OPEN_METEO_ID])
    if CONF_FORECAST_VALID in config:
        b = await binary_sensor.new_binary_sensor(config[CONF_FORECAST_VALID])
        cg.add(hub.set_valid_binary_sensor(b))
