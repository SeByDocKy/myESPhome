import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC
from .. import bno055_ns, BNO055Component, CONF_BNO055_ID

DEPENDENCIES = ["bno055"]

BNO055TextSensor = bno055_ns.class_(
    "BNO055TextSensor", text_sensor.TextSensor, cg.Parented.template(BNO055Component)
)
BNO055TextSensorType = bno055_ns.enum("BNO055TextSensorType", is_class=True)

CONF_SYSTEM_STATUS = "system_status"
CONF_SYSTEM_ERROR = "system_error"

# Icon conventions: mdi:state-machine for a state, as in the `ez1m` component's
# inverter_state text sensor.
TEXT_SENSOR_TYPES = {
    CONF_SYSTEM_STATUS: text_sensor.text_sensor_schema(
        BNO055TextSensor,
        icon="mdi:state-machine",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    CONF_SYSTEM_ERROR: text_sensor.text_sensor_schema(
        BNO055TextSensor,
        icon="mdi:alert-circle-outline",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BNO055_ID): cv.use_id(BNO055Component),
        **{cv.Optional(key): schema for key, schema in TEXT_SENSOR_TYPES.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BNO055_ID])
    for key in TEXT_SENSOR_TYPES:
        if key not in config:
            continue
        conf = config[key]
        sens = await text_sensor.new_text_sensor(conf)
        await cg.register_parented(sens, hub)
        cg.add(hub.register_text_sensor(sens, getattr(BNO055TextSensorType, key.upper())))
