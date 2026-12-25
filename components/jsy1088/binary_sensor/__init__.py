import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_CONNECTIVITY, DEVICE_CLASS_PROBLEM, ENTITY_CATEGORY_DIAGNOSTIC

from .. import CHANNELS, CONF_JSY1088_ID, JSY1088_PLATFORM_SCHEMA, jsy1088_ns

DEPENDENCIES = ["jsy1088"]

AlarmType = jsy1088_ns.enum("AlarmType", True)

ALARMS = {
    "voltage_alarm": AlarmType.VOLTAGE,
    "current_alarm": AlarmType.CURRENT,
    "temperature_alarm": AlarmType.TEMPERATURE,
}

CONF_STATUS = "status"

CONFIG_SCHEMA = JSY1088_PLATFORM_SCHEMA.extend(
    {
        **{
            cv.Optional(f"{key}{ch}"): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_PROBLEM, icon="mdi:alert"
            )
            for ch in CHANNELS
            for key in ALARMS
        },
        cv.Optional(CONF_STATUS): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_CONNECTIVITY, entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_JSY1088_ID])
    for ch in CHANNELS:
        for key, kind in ALARMS.items():
            if conf := config.get(f"{key}{ch}"):
                cg.add(hub.set_alarm(ch - 1, kind, await binary_sensor.new_binary_sensor(conf)))
    if conf := config.get(CONF_STATUS):
        cg.add(hub.set_status(await binary_sensor.new_binary_sensor(conf)))
