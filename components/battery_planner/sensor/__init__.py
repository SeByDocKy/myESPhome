import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    DEVICE_CLASS_POWER,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_WATT,
)

from .. import CONF_BATTERY_PLANNER_ID, BatteryPlanner

DEPENDENCIES = ["battery_planner"]

CONF_PLANNED_POWER = "planned_power"
CONF_EXPECTED_COST = "expected_cost"
CONF_COMPUTE_TIME = "compute_time"
CONF_LOAD_POWER = "load_power"
CONF_CHARGE_SETPOINT = "charge_setpoint"
CONF_DISCHARGE_SETPOINT = "discharge_setpoint"
CONF_CURRENT_PRICE = "current_price"


def _power(icon):
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_WATT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_POWER,
        state_class=STATE_CLASS_MEASUREMENT,
        icon=icon,
    )


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BATTERY_PLANNER_ID): cv.use_id(BatteryPlanner),
        cv.Optional(CONF_PLANNED_POWER): _power("mdi:battery-sync"),
        cv.Optional(CONF_EXPECTED_COST): sensor.sensor_schema(
            unit_of_measurement="EUR", accuracy_decimals=3, icon="mdi:currency-eur"
        ),
        cv.Optional(CONF_COMPUTE_TIME): sensor.sensor_schema(
            unit_of_measurement="ms",
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:timer-outline",
        ),
        cv.Optional(CONF_LOAD_POWER): _power("mdi:home-lightning-bolt"),
        cv.Optional(CONF_CHARGE_SETPOINT): _power("mdi:battery-arrow-up"),
        cv.Optional(CONF_DISCHARGE_SETPOINT): _power("mdi:battery-arrow-down"),
        cv.Optional(CONF_CURRENT_PRICE): sensor.sensor_schema(
            unit_of_measurement="EUR/kWh", accuracy_decimals=4, icon="mdi:cash-clock"
        ),
    }
)

_SETTERS = {
    CONF_PLANNED_POWER: "set_planned_power_sensor",
    CONF_EXPECTED_COST: "set_expected_cost_sensor",
    CONF_COMPUTE_TIME: "set_compute_time_sensor",
    CONF_LOAD_POWER: "set_load_power_sensor",
    CONF_CHARGE_SETPOINT: "set_charge_setpoint_sensor",
    CONF_DISCHARGE_SETPOINT: "set_discharge_setpoint_sensor",
    CONF_CURRENT_PRICE: "set_current_price_sensor",
}


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BATTERY_PLANNER_ID])
    for key, setter in _SETTERS.items():
        if key in config:
            s = await sensor.new_sensor(config[key])
            cg.add(getattr(hub, setter)(s))
