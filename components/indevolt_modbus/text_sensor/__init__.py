import esphome.codegen as cg
from esphome.components import text_sensor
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

SPECS = specs("text_sensor")

IndevoltModbusTextSensor = indevolt_modbus_ns.class_(
    "IndevoltModbusTextSensor", text_sensor.TextSensor, cg.Component
)
TextKind = indevolt_modbus_ns.enum("TextKind", True)

KINDS = {
    "char": TextKind.CHAR,
    "states": TextKind.STATES,
    "bits": TextKind.BITS,
    "version3": TextKind.VERSION3,
    "version2": TextKind.VERSION2,
    "version1": TextKind.VERSION1,
}

CONFIG_SCHEMA = INDEVOLT_MODBUS_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): text_sensor.text_sensor_schema(
            IndevoltModbusTextSensor, **entity_kwargs(spec, "icon", "entity_category")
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
        var = await text_sensor.new_text_sensor(conf)
        await cg.register_component(var, conf)

        vtype = "RAW" if spec["kind"] in ("char", "bits") else "U_WORD"
        cg.add(
            var.configure(
                spec["register"],
                spec["count"],
                SENSOR_VALUE_TYPE[vtype],
                MODBUS_REGISTER_TYPE["holding"],
            )
        )
        cg.add(var.set_kind(KINDS[spec["kind"]]))
        for value, label in spec.get("states", {}).items():
            cg.add(var.add_state(value, label))
        for bit, name in spec.get("bits", {}).items():
            cg.add(var.add_bit(bit, name))
        cg.add(hub.add_item(var, is_slow(spec)))
