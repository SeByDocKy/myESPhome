import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import sensor
from esphome.const import (
    CONF_NAME,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_POWER,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_WATT,
    UNIT_KILOWATT_HOURS,
    UNIT_MINUTE,
    UNIT_EMPTY,
    ICON_EMPTY,
)

from .. import CONF_OPEN_METEO_ID, OpenMeteoComponent

CONF_FORECAST_POWER = "forecast_power"
CONF_ENERGY_REMAINING_TODAY = "energy_remaining_today"
CONF_ENERGY_TOMORROW = "energy_tomorrow"
CONF_CALIBRATION_FACTOR = "calibration_factor"
CONF_FORECAST_AGE = "forecast_age"
CONF_REQUEST_TIME = "request_time"
CONF_PLANE_POWER = "plane_power"
CONF_PLANE = "plane"

DEPENDENCIES = ["open_meteo"]

_PLANE_POWER_SCHEMA = sensor.sensor_schema(
    unit_of_measurement=UNIT_WATT,
    accuracy_decimals=0,
    device_class=DEVICE_CLASS_POWER,
    state_class=STATE_CLASS_MEASUREMENT,
    icon="mdi:solar-panel",
).extend({cv.Required(CONF_PLANE): cv.string_strict})

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_OPEN_METEO_ID): cv.use_id(OpenMeteoComponent),
        cv.Optional(CONF_FORECAST_POWER): sensor.sensor_schema(
            unit_of_measurement=UNIT_WATT,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_POWER,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:solar-power",
        ),
        cv.Optional(CONF_ENERGY_REMAINING_TODAY): sensor.sensor_schema(
            unit_of_measurement=UNIT_KILOWATT_HOURS,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_ENERGY,
            icon="mdi:solar-power-variant",
        ),
        cv.Optional(CONF_ENERGY_TOMORROW): sensor.sensor_schema(
            unit_of_measurement=UNIT_KILOWATT_HOURS,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_ENERGY,
            icon="mdi:solar-power-variant-outline",
        ),
        cv.Optional(CONF_CALIBRATION_FACTOR): sensor.sensor_schema(
            unit_of_measurement=UNIT_EMPTY,
            accuracy_decimals=3,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:tune-vertical",
        ),
        cv.Optional(CONF_FORECAST_AGE): sensor.sensor_schema(
            unit_of_measurement=UNIT_MINUTE,
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:timer-sand",
        ),
        cv.Optional(CONF_REQUEST_TIME): sensor.sensor_schema(
            unit_of_measurement="ms",
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:timer-outline",
        ),
        cv.Optional(CONF_PLANE_POWER): cv.ensure_list(_PLANE_POWER_SCHEMA),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OPEN_METEO_ID])
    for key, setter in (
        (CONF_FORECAST_POWER, hub.set_forecast_power_sensor),
        (CONF_ENERGY_REMAINING_TODAY, hub.set_energy_remaining_today_sensor),
        (CONF_ENERGY_TOMORROW, hub.set_energy_tomorrow_sensor),
        (CONF_CALIBRATION_FACTOR, hub.set_calibration_factor_sensor),
        (CONF_FORECAST_AGE, hub.set_age_sensor),
        (CONF_REQUEST_TIME, hub.set_request_time_sensor),
    ):
        if key in config:
            s = await sensor.new_sensor(config[key])
            cg.add(setter(s))
    for conf in config.get(CONF_PLANE_POWER, []):
        s = await sensor.new_sensor(conf)
        cg.add(hub.add_plane_forecast_sensor(conf[CONF_PLANE], s))
