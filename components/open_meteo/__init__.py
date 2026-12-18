"""Open-Meteo PV forecast hub for ESPHome.

Fetches irradiance on the tilted plane of each PV string from Open-Meteo, converts it to AC power
and exposes the result through the provider-agnostic solar_forecast interface.
"""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import CONF_ID, CONF_NAME, CONF_LATITUDE, CONF_LONGITUDE, CONF_MAX_POWER

from esphome.components.solar_forecast import SolarForecastProvider

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["http_request"]
AUTO_LOAD = ["json", "solar_forecast", "sensor", "text_sensor", "binary_sensor"]

CONF_EFFICIENCY = "efficiency"
CONF_OPEN_METEO_ID = "open_meteo_id"
CONF_PLANES = "planes"
CONF_KWP = "kwp"
CONF_TILT = "tilt"
CONF_AZIMUTH = "azimuth"
CONF_POWER_SENSOR = "power_sensor"
CONF_TOTAL_POWER_SENSOR = "total_power_sensor"
CONF_AUTO_CALIBRATE = "auto_calibrate"
CONF_FORECAST_MAX_AGE = "forecast_max_age"
CONF_FORECAST_STEPS = "forecast_steps"
CONF_INTERVAL_END_TIMESTAMPS = "interval_end_timestamps"

open_meteo_ns = cg.esphome_ns.namespace("open_meteo")
OpenMeteoComponent = open_meteo_ns.class_(
    "OpenMeteoComponent", cg.PollingComponent, SolarForecastProvider
)

PLANE_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_NAME): cv.string_strict,
        cv.Required(CONF_KWP): cv.float_range(min=0.01, max=1000),
        cv.Required(CONF_TILT): cv.float_range(min=0, max=90),
        cv.Required(CONF_AZIMUTH): cv.float_range(min=0, max=360),
        cv.Optional(CONF_EFFICIENCY, default=1.0): cv.float_range(min=0.1, max=1.5),
        cv.Optional(CONF_MAX_POWER, default=0): cv.float_range(min=0),
        cv.Optional(CONF_POWER_SENSOR): cv.use_id(sensor.Sensor),
    }
)


def _unique_plane_names(planes):
    names = [p[CONF_NAME] for p in planes]
    if len(set(names)) != len(names):
        raise cv.Invalid("plane names must be unique")
    if len(planes) > 8:
        raise cv.Invalid("at most 8 planes are supported")
    return planes


CONFIG_SCHEMA = cv.All(
    cv.only_with_framework("esp-idf"),
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(OpenMeteoComponent),
            cv.Required(CONF_LATITUDE): cv.float_range(min=-90, max=90),
            cv.Required(CONF_LONGITUDE): cv.float_range(min=-180, max=180),
            cv.Required(CONF_PLANES): cv.All(cv.ensure_list(PLANE_SCHEMA), cv.Length(min=1), _unique_plane_names),
            cv.Optional(CONF_EFFICIENCY, default=0.93): cv.float_range(min=0.1, max=1.5),
            cv.Optional(CONF_AUTO_CALIBRATE, default=True): cv.boolean,
            cv.Optional(CONF_TOTAL_POWER_SENSOR): cv.use_id(sensor.Sensor),
            cv.Optional(CONF_MAX_POWER, default=0): cv.float_range(min=0),
            cv.Optional(CONF_FORECAST_MAX_AGE, default="6h"): cv.positive_time_period_seconds,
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
    cg.add(var.set_efficiency(config[CONF_EFFICIENCY]))
    cg.add(var.set_auto_calibrate(config[CONF_AUTO_CALIBRATE]))
    cg.add(var.set_max_power(config[CONF_MAX_POWER]))
    cg.add(var.set_forecast_max_age(config[CONF_FORECAST_MAX_AGE].total_seconds))
    cg.add(var.set_forecast_steps(config[CONF_FORECAST_STEPS]))
    cg.add(var.set_interval_end_timestamps(config[CONF_INTERVAL_END_TIMESTAMPS]))

    if CONF_TOTAL_POWER_SENSOR in config:
        s = await cg.get_variable(config[CONF_TOTAL_POWER_SENSOR])
        cg.add(var.set_total_power_sensor(s))

    for i, plane in enumerate(config[CONF_PLANES]):
        cg.add(
            var.add_plane(
                plane[CONF_NAME],
                plane[CONF_KWP],
                plane[CONF_TILT],
                plane[CONF_AZIMUTH],
                plane[CONF_EFFICIENCY],
                plane[CONF_MAX_POWER],
            )
        )
        if CONF_POWER_SENSOR in plane:
            s = await cg.get_variable(plane[CONF_POWER_SENSOR])
            cg.add(var.set_plane_power_sensor(i, s))
