import esphome.config_validation as cv
import esphome.codegen as cg
from esphome.components import sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC, STATE_CLASS_MEASUREMENT

from .. import CONF_SOLCAST_ID, SolcastComponent

CONF_REQUEST_TIME = "request_time"
CONF_API_CALLS_USED = "api_calls_used"
CONF_API_CALLS_REMAINING = "api_calls_remaining"
DEPENDENCIES = ["solcast"]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SOLCAST_ID): cv.use_id(SolcastComponent),
        cv.Optional(CONF_REQUEST_TIME): sensor.sensor_schema(
            unit_of_measurement="ms",
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:timer-outline",
        ),
        cv.Optional(CONF_API_CALLS_USED): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:counter",
        ),
        cv.Optional(CONF_API_CALLS_REMAINING): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:counter",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SOLCAST_ID])
    if CONF_REQUEST_TIME in config:
        s = await sensor.new_sensor(config[CONF_REQUEST_TIME])
        cg.add(hub.set_request_time_sensor(s))
    if CONF_API_CALLS_USED in config:
        s = await sensor.new_sensor(config[CONF_API_CALLS_USED])
        cg.add(hub.set_calls_used_sensor(s))
    if CONF_API_CALLS_REMAINING in config:
        s = await sensor.new_sensor(config[CONF_API_CALLS_REMAINING])
        cg.add(hub.set_calls_remaining_sensor(s))
