"""solar_forecast hub: PV planes, provider fallback, calibration and entities.

Providers (open_weather, forecast_solar, ...) only fetch the raw power of each plane;
the hub merges them and exposes one provider-independent forecast.
"""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import CONF_ID, CONF_NAME, CONF_MAX_POWER

CODEOWNERS = ["@SeByDocKy"]
AUTO_LOAD = ["sensor", "text_sensor", "binary_sensor"]

CONF_SOLAR_FORECAST_ID = "solar_forecast_id"
CONF_PROVIDERS = "providers"
CONF_PLANES = "planes"
CONF_KWP = "kwp"
CONF_TILT = "tilt"
CONF_AZIMUTH = "azimuth"
CONF_EFFICIENCY = "efficiency"
CONF_POWER_SENSOR = "power_sensor"
CONF_TOTAL_POWER_SENSOR = "total_power_sensor"
CONF_AUTO_CALIBRATE = "auto_calibrate"
CONF_FORECAST_MAX_AGE = "forecast_max_age"

solar_forecast_ns = cg.esphome_ns.namespace("solar_forecast")
SolarProvider = solar_forecast_ns.class_("SolarProvider")
SolarForecastSource = solar_forecast_ns.class_("SolarForecastSource")
SolarForecastHub = solar_forecast_ns.class_("SolarForecastHub", cg.Component, SolarForecastSource)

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


def _validate_planes(planes):
    names = [p[CONF_NAME] for p in planes]
    if len(set(names)) != len(names):
        raise cv.Invalid("plane names must be unique")
    if len(planes) > 8:
        raise cv.Invalid("at most 8 planes are supported")
    return planes


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(SolarForecastHub),
        cv.Required(CONF_PROVIDERS): cv.All(cv.ensure_list(cv.use_id(SolarProvider)), cv.Length(min=1)),
        cv.Required(CONF_PLANES): cv.All(cv.ensure_list(PLANE_SCHEMA), cv.Length(min=1), _validate_planes),
        cv.Optional(CONF_EFFICIENCY, default=0.93): cv.float_range(min=0.1, max=1.5),
        cv.Optional(CONF_AUTO_CALIBRATE, default=True): cv.boolean,
        cv.Optional(CONF_TOTAL_POWER_SENSOR): cv.use_id(sensor.Sensor),
        cv.Optional(CONF_MAX_POWER, default=0): cv.float_range(min=0),
        cv.Optional(CONF_FORECAST_MAX_AGE, default="6h"): cv.positive_time_period_seconds,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_efficiency(config[CONF_EFFICIENCY]))
    cg.add(var.set_auto_calibrate(config[CONF_AUTO_CALIBRATE]))
    cg.add(var.set_max_power(config[CONF_MAX_POWER]))
    cg.add(var.set_forecast_max_age(config[CONF_FORECAST_MAX_AGE].total_seconds))

    for pid in config[CONF_PROVIDERS]:
        prov = await cg.get_variable(pid)
        cg.add(var.add_provider(prov))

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
