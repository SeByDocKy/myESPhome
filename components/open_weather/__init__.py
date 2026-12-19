"""Open-Meteo PV forecast provider for the solar_forecast hub."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import solar_forecast
from esphome.const import CONF_ID, CONF_LATITUDE, CONF_LONGITUDE

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["http_request"]
AUTO_LOAD = ["json", "solar_forecast"]

CONF_OPEN_WEATHER_ID = "open_weather_id"
CONF_FORECAST_STEPS = "forecast_steps"
CONF_INTERVAL_END_TIMESTAMPS = "interval_end_timestamps"

open_weather_ns = cg.esphome_ns.namespace("open_weather")
OpenWeatherComponent = open_weather_ns.class_("OpenWeatherComponent", cg.PollingComponent, solar_forecast.SolarProvider)

CONFIG_SCHEMA = cv.All(
    cv.only_with_framework("esp-idf"),
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(OpenWeatherComponent),
            cv.Required(CONF_LATITUDE): cv.float_range(min=-90, max=90),
            cv.Required(CONF_LONGITUDE): cv.float_range(min=-180, max=180),
            cv.Optional(CONF_FORECAST_STEPS, default=192): cv.int_range(min=8, max=384),
            cv.Optional(CONF_INTERVAL_END_TIMESTAMPS, default=True): cv.boolean,
        }
    ).extend(cv.polling_component_schema("15min")),
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_latitude(config[CONF_LATITUDE]))
    cg.add(var.set_longitude(config[CONF_LONGITUDE]))
    cg.add(var.set_forecast_steps(config[CONF_FORECAST_STEPS]))
    cg.add(var.set_interval_end_timestamps(config[CONF_INTERVAL_END_TIMESTAMPS]))
