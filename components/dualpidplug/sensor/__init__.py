import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    DEVICE_CLASS_POWER,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_WATT,
)

from .. import CONF_DUALPIDPLUG_ID, DualPidPlug

DEPENDENCIES = ["dualpidplug"]

# key: (setter, icon, entity category)
SENSORS = {
    "error": ("set_error_sensor", "mdi:delta", ENTITY_CATEGORY_DIAGNOSTIC),
    "input": ("set_input_echo_sensor", "mdi:transmission-tower", ENTITY_CATEGORY_DIAGNOSTIC),
    "target": ("set_target_sensor", "mdi:target", None),
    "charging_power": ("set_charging_power_sensor", "mdi:battery-arrow-up", None),
    "discharging_power": ("set_discharging_power_sensor", "mdi:battery-arrow-down", None),
}


def _schema(icon, category):
    kwargs = {
        "unit_of_measurement": UNIT_WATT,
        "device_class": DEVICE_CLASS_POWER,
        "state_class": STATE_CLASS_MEASUREMENT,
        "accuracy_decimals": 0,
        "icon": icon,
    }
    if category is not None:
        kwargs["entity_category"] = category
    return sensor.sensor_schema(**kwargs)


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUALPIDPLUG_ID): cv.use_id(DualPidPlug),
        **{cv.Optional(key): _schema(icon, cat) for key, (_setter, icon, cat) in SENSORS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_DUALPIDPLUG_ID])
    for key, (setter, _icon, _cat) in SENSORS.items():
        if key in config:
            cg.add(getattr(hub, setter)(await sensor.new_sensor(config[key])))
