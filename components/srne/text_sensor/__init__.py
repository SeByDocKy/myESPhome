import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv

from .. import (
    CONF_SRNE_ID,
    SRNE_PLATFORM_SCHEMA,
    configure_item,
    entity_kwargs,
    register_item,
    srne_ns,
)
from ..registers import TEXT_SENSORS

DEPENDENCIES = ["srne"]

SrneTextSensor = srne_ns.class_("SrneTextSensor", text_sensor.TextSensor, cg.Component)
TextKind = srne_ns.enum("TextKind", True)

KINDS = {
    "product_model": TextKind.PRODUCT_MODEL,
    "product_type": TextKind.PRODUCT_TYPE,
    "charging_mode": TextKind.CHARGING_MODE,
    "battery_type": TextKind.BATTERY_TYPE,
    "faults_hi": TextKind.FAULTS_HI,
    "faults_low": TextKind.FAULTS_LOW,
}

CONFIG_SCHEMA = SRNE_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): text_sensor.text_sensor_schema(
            SrneTextSensor, **entity_kwargs(spec, "icon", "entity_category")
        )
        for key, spec in TEXT_SENSORS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SRNE_ID])

    for key, conf in config.items():
        if key not in TEXT_SENSORS:
            continue
        spec = TEXT_SENSORS[key]
        var = await text_sensor.new_text_sensor(conf)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)

        configure_item(var, {**spec, "vtype": "U_WORD", "sign": 0})
        cg.add(var.set_kind(KINDS[spec["kind"]]))
        register_item(hub, var, spec)
