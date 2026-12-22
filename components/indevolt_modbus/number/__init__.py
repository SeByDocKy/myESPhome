import esphome.codegen as cg
from esphome.components import number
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

SPECS = specs("number")

IndevoltModbusNumber = indevolt_modbus_ns.class_("IndevoltModbusNumber", number.Number, cg.Component)

CONFIG_SCHEMA = INDEVOLT_MODBUS_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): number.number_schema(
            IndevoltModbusNumber,
            **entity_kwargs(spec, "unit_of_measurement", "icon", "entity_category"),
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
        var = await number.new_number(
            conf,
            min_value=spec["min"],
            max_value=spec["max"],
            step=spec["step"],
        )
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)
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
