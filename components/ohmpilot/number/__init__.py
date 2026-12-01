import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_CONFIG,
    UNIT_CELSIUS,
    UNIT_WATT,
)
from esphome.core import CORE

from .. import CONF_MAX_POWER, CONF_OHMPILOT_ID, OHMPILOT_PLATFORM_SCHEMA, ohmpilot_ns

DEPENDENCIES = ["ohmpilot"]

CONF_POWER_SETPOINT = "power_setpoint"
CONF_MAX_TEMPERATURE = "max_temperature"

PowerSetpointNumber = ohmpilot_ns.class_("PowerSetpointNumber", number.Number, cg.Component)
MaxTemperatureNumber = ohmpilot_ns.class_("MaxTemperatureNumber", number.Number, cg.Component)

CONFIG_SCHEMA = OHMPILOT_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(CONF_POWER_SETPOINT): number.number_schema(
            PowerSetpointNumber,
            unit_of_measurement=UNIT_WATT,
            device_class=DEVICE_CLASS_POWER,
            icon="mdi:flash",
        ),
        cv.Optional(CONF_MAX_TEMPERATURE): number.number_schema(
            MaxTemperatureNumber,
            unit_of_measurement=UNIT_CELSIUS,
            device_class=DEVICE_CLASS_TEMPERATURE,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:thermometer-high",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_OHMPILOT_ID])
    max_power = next(
        c[CONF_MAX_POWER] for c in CORE.config["ohmpilot"] if c["id"].id == config[CONF_OHMPILOT_ID].id
    )
    for key, maximum, step in ((CONF_POWER_SETPOINT, max_power, 1), (CONF_MAX_TEMPERATURE, 90, 1)):
        if conf := config.get(key):
            var = await number.new_number(conf, min_value=0, max_value=maximum, step=step)
            await cg.register_component(var, conf)
            await cg.register_parented(var, hub)
