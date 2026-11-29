import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_HIBATTERY_ID, HiBatteryHub, hibattery_ns

DEPENDENCIES = ["hibattery"]

TextKind = hibattery_ns.enum("TextKind", True)

# config key -> (TextKind member, schema attributes)
TEXT_SENSORS = {
    "battery_status": ("BATTERY_STATUS", dict(icon="mdi:battery-sync")),
    "ems_mode": ("EMS_MODE", dict(icon="mdi:cog-outline")),
    "tou_result": ("TOU_RESULT", dict(icon="mdi:calendar-check", entity_category=ENTITY_CATEGORY_DIAGNOSTIC)),
    "tou_plan_readback": (
        "TOU_PLAN_READBACK",
        dict(icon="mdi:calendar-search", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_HIBATTERY_ID): cv.use_id(HiBatteryHub),
        **{cv.Optional(key): text_sensor.text_sensor_schema(**attrs) for key, (_k, attrs) in TEXT_SENSORS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_HIBATTERY_ID])
    for key, (kind, _attrs) in TEXT_SENSORS.items():
        if key in config:
            var = await text_sensor.new_text_sensor(config[key])
            cg.add(hub.add_text_sensor(getattr(TextKind, kind), var))
