import esphome.codegen as cg
from esphome.components import select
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

SPECS = specs("select")

IndevoltModbusSelect = indevolt_modbus_ns.class_("IndevoltModbusSelect", select.Select, cg.Component)

CONFIG_SCHEMA = INDEVOLT_MODBUS_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): select.select_schema(
            IndevoltModbusSelect,
            **entity_kwargs(spec, "icon", "entity_category"),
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
        # Options in register value order; the n-th option maps to the n-th value
        options = sorted(spec["options"].items(), key=lambda item: item[1])
        var = await select.new_select(conf, options=[name for name, _ in options])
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
        for _, value in options:
            cg.add(var.add_value(value))
        cg.add(hub.add_item(var, is_slow(spec)))
