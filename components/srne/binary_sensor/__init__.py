import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv

from .. import (
    CONF_SRNE_ID,
    SRNE_PLATFORM_SCHEMA,
    configure_item,
    entity_kwargs,
    register_item,
    srne_ns,
)
from ..registers import BINARY_SENSORS

DEPENDENCIES = ["srne"]

SrneBinarySensor = srne_ns.class_("SrneBinarySensor", binary_sensor.BinarySensor, cg.Component)

CONFIG_SCHEMA = SRNE_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): binary_sensor.binary_sensor_schema(
            SrneBinarySensor, **entity_kwargs(spec, "icon", "entity_category", "device_class")
        )
        for key, spec in BINARY_SENSORS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SRNE_ID])

    for key, conf in config.items():
        if key not in BINARY_SENSORS:
            continue
        spec = BINARY_SENSORS[key]
        var = await binary_sensor.new_binary_sensor(conf)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)

        if spec["register"] is not None:
            configure_item(var, {**spec, "count": 1})
            register_item(hub, var, spec)
        else:
            # Connectivity of the modbus_controller: no register of its own, the hub reads the battery SOC to know
            # that the controller answers
            cg.add(var.set_status(True))
            cg.add(hub.add_listener(var))
            cg.add(hub.require_heartbeat())
