import esphome.codegen as cg
from esphome.components import sensor
from esphome.components.modbus.helpers import MODBUS_REGISTER_TYPE, SENSOR_VALUE_TYPE
import esphome.config_validation as cv

from .. import (
    CONF_INDEVOLT_MODBUS_ID,
    INDEVOLT_MODBUS_PLATFORM_SCHEMA,
    entity_kwargs,
    indevolt_modbus_ns,
    is_slow,
    specs,
)

DEPENDENCIES = ["indevolt_modbus"]

SPECS = specs("sensor")

IndevoltModbusSensor = indevolt_modbus_ns.class_("IndevoltModbusSensor", sensor.Sensor, cg.Component)

CONFIG_SCHEMA = INDEVOLT_MODBUS_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): sensor.sensor_schema(
            IndevoltModbusSensor,
            **entity_kwargs(
                spec,
                "unit_of_measurement",
                "icon",
                "entity_category",
                "device_class",
                "state_class",
                "accuracy_decimals",
            ),
        )
        for key, spec in SPECS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_INDEVOLT_MODBUS_ID])

    for key, conf in config.items():
        if key not in SPECS:
            continue
        spec = SPECS[key]
        var = await sensor.new_sensor(conf)
        await cg.register_component(var, conf)
        cg.add(
            var.configure(
                spec["register"],
                spec["count"],
                SENSOR_VALUE_TYPE[spec["vtype"]],
                MODBUS_REGISTER_TYPE["holding"],
            )
        )
        cg.add(var.set_scale(spec.get("scale", 1)))
        cg.add(hub.add_item(var, is_slow(spec)))
