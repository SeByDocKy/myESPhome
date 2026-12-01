import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_KILOWATT_HOURS,
    UNIT_WATT,
)

from .. import CONF_OHMPILOT_ID, OHMPILOT_PLATFORM_SCHEMA

DEPENDENCIES = ["ohmpilot"]

TYPES = {
    "power": sensor.sensor_schema(unit_of_measurement=UNIT_WATT, icon="mdi:water-boiler", accuracy_decimals=0, device_class=DEVICE_CLASS_POWER, state_class=STATE_CLASS_MEASUREMENT),
    "current": sensor.sensor_schema(unit_of_measurement=UNIT_AMPERE, icon="mdi:current-ac", accuracy_decimals=2, device_class=DEVICE_CLASS_CURRENT, state_class=STATE_CLASS_MEASUREMENT),
    "energy": sensor.sensor_schema(unit_of_measurement=UNIT_KILOWATT_HOURS, icon="mdi:lightning-bolt", accuracy_decimals=3, device_class=DEVICE_CLASS_ENERGY, state_class=STATE_CLASS_TOTAL_INCREASING),
    "temperature": sensor.sensor_schema(unit_of_measurement=UNIT_CELSIUS, icon="mdi:thermometer-water", accuracy_decimals=1, device_class=DEVICE_CLASS_TEMPERATURE, state_class=STATE_CLASS_MEASUREMENT),
    "status_code": sensor.sensor_schema(icon="mdi:information-outline", accuracy_decimals=0, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "applied_setpoint": sensor.sensor_schema(unit_of_measurement=UNIT_WATT, icon="mdi:target", accuracy_decimals=0, device_class=DEVICE_CLASS_POWER, state_class=STATE_CLASS_MEASUREMENT),
    "device_max_power": sensor.sensor_schema(unit_of_measurement=UNIT_WATT, icon="mdi:flash-triangle", accuracy_decimals=0, device_class=DEVICE_CLASS_POWER, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "heater_max_power": sensor.sensor_schema(unit_of_measurement=UNIT_WATT, icon="mdi:heating-coil", accuracy_decimals=0, device_class=DEVICE_CLASS_POWER, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "min_temperature_1": sensor.sensor_schema(unit_of_measurement=UNIT_CELSIUS, icon="mdi:thermometer-low", accuracy_decimals=1, device_class=DEVICE_CLASS_TEMPERATURE, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    "max_temperature_setting": sensor.sensor_schema(unit_of_measurement=UNIT_CELSIUS, icon="mdi:thermometer-high", accuracy_decimals=1, device_class=DEVICE_CLASS_TEMPERATURE, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
}

CONFIG_SCHEMA = OHMPILOT_PLATFORM_SCHEMA.extend({cv.Optional(key): schema for key, schema in TYPES.items()})


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OHMPILOT_ID])
    for key in TYPES:
        if conf := config.get(key):
            var = await sensor.new_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_sensor")(var))
