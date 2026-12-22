import esphome.codegen as cg
from esphome.components import binary_sensor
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

SPECS = specs("binary_sensor")

IndevoltModbusBinarySensor = indevolt_modbus_ns.class_(
    "IndevoltModbusBinarySensor", binary_sensor.BinarySensor, cg.Component
)
BinaryKind = indevolt_modbus_ns.enum("BinaryKind", True)

KINDS = {"bool": BinaryKind.BOOL, "bits_any": BinaryKind.BITS_ANY}

CONFIG_SCHEMA = INDEVOLT_MODBUS_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): binary_sensor.binary_sensor_schema(
            IndevoltModbusBinarySensor,
            **entity_kwargs(spec, "icon", "entity_category", "device_class"),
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
        var = await binary_sensor.new_binary_sensor(conf)
        await cg.register_component(var, conf)

        if spec["kind"] == "connection":
            # No register: the hub reports whether the battery answers
            cg.add(hub.set_connection_sensor(var))
            continue

        cg.add(
            var.configure(
                spec["register"],
                spec["count"],
                SENSOR_VALUE_TYPE["RAW" if spec["count"] > 1 else "U_WORD"],
                MODBUS_REGISTER_TYPE["holding"],
            )
        )
        cg.add(var.set_kind(KINDS[spec["kind"]]))
        cg.add(hub.add_item(var, is_slow(spec)))
