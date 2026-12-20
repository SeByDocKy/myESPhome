import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_SOLCAST_ID, SolcastComponent

CONF_STATUS = "status"
CONF_LAST_UPDATE = "last_update"
CONF_NEXT_UPDATE = "next_update"
DEPENDENCIES = ["solcast"]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SOLCAST_ID): cv.use_id(SolcastComponent),
        cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:weather-sunny-alert"
        ),
        cv.Optional(CONF_LAST_UPDATE): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:clock-check-outline"
        ),
        cv.Optional(CONF_NEXT_UPDATE): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:clock-outline"
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SOLCAST_ID])
    if CONF_STATUS in config:
        t = await text_sensor.new_text_sensor(config[CONF_STATUS])
        cg.add(hub.set_status_text_sensor(t))
    if CONF_LAST_UPDATE in config:
        t = await text_sensor.new_text_sensor(config[CONF_LAST_UPDATE])
        cg.add(hub.set_last_update_text_sensor(t))
    if CONF_NEXT_UPDATE in config:
        t = await text_sensor.new_text_sensor(config[CONF_NEXT_UPDATE])
        cg.add(hub.set_next_update_text_sensor(t))
