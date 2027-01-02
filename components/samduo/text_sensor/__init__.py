import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA

DEPENDENCIES = ["samduo"]

# (key, icon, diagnostic). The position MUST match the TextKind enum in samduo.h.
TEXT_SENSORS = [
    ("serial_number", "mdi:identifier", True),
    ("inverter_status", "mdi:state-machine", True),
    ("battery_status", "mdi:battery-sync", False),
    ("inverter_version", "mdi:chip", True),
    ("bms_version", "mdi:chip", True),
    ("ems_version", "mdi:chip", True),
]


def _schema(icon, diagnostic):
    kwargs = dict(icon=icon)
    if diagnostic:
        kwargs["entity_category"] = ENTITY_CATEGORY_DIAGNOSTIC
    return text_sensor.text_sensor_schema(**kwargs)


CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {cv.Optional(key): _schema(icon, diag) for key, icon, diag in TEXT_SENSORS}
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    for kind, (key, _icon, _diag) in enumerate(TEXT_SENSORS):
        if key in config:
            var = await text_sensor.new_text_sensor(config[key])
            cg.add(hub.set_text_sensor(kind, var))
