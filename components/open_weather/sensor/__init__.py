import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_OPEN_WEATHER_ID, OpenWeatherComponent

CONF_REQUEST_TIME = "request_time"
DEPENDENCIES = ["open_weather"]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_OPEN_WEATHER_ID): cv.use_id(OpenWeatherComponent),
        cv.Optional(CONF_REQUEST_TIME): sensor.sensor_schema(
            unit_of_measurement="ms",
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:timer-outline",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OPEN_WEATHER_ID])
    if CONF_REQUEST_TIME in config:
        s = await sensor.new_sensor(config[CONF_REQUEST_TIME])
        cg.add(hub.set_request_time_sensor(s))
