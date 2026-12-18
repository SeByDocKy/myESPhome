import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_TEMPO_ID, TempoComponent

DEPENDENCIES = ["tempo"]

CONF_TODAY = "today"
CONF_TOMORROW = "tomorrow"
CONF_STATUS = "status"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_TEMPO_ID): cv.use_id(TempoComponent),
        cv.Optional(CONF_TODAY): text_sensor.text_sensor_schema(icon="mdi:calendar-today"),
        cv.Optional(CONF_TOMORROW): text_sensor.text_sensor_schema(icon="mdi:calendar-arrow-right"),
        cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:cloud-sync"
        ),
    }
)

_SETTERS = {
    CONF_TODAY: "set_today_text_sensor",
    CONF_TOMORROW: "set_tomorrow_text_sensor",
    CONF_STATUS: "set_status_text_sensor",
}


async def to_code(config):
    hub = await cg.get_variable(config[CONF_TEMPO_ID])
    for key, setter in _SETTERS.items():
        if key in config:
            t = await text_sensor.new_text_sensor(config[key])
            cg.add(getattr(hub, setter)(t))
