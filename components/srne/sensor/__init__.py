import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv

from .. import (
    CONF_SRNE_ID,
    SRNE_PLATFORM_SCHEMA,
    configure_item,
    entity_kwargs,
    register_item,
    srne_ns,
)
from ..registers import SENSORS

DEPENDENCIES = ["srne"]

SrneSensor = srne_ns.class_("SrneSensor", sensor.Sensor, cg.Component)
CalcMode = srne_ns.enum("CalcMode", True)

CALC_MODES = {
    "charging_power": CalcMode.CHARGING_POWER,
    "pv_battery_ratio": CalcMode.PV_BATTERY_RATIO,
    "battery_coefficient": CalcMode.BATTERY_COEFFICIENT,
}

CONFIG_SCHEMA = SRNE_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): sensor.sensor_schema(
            SrneSensor,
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
        for key, spec in SENSORS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SRNE_ID])

    for key, conf in config.items():
        if key not in SENSORS:
            continue
        spec = SENSORS[key]
        var = await sensor.new_sensor(conf)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)

        configure_item(var, spec)
        cg.add(var.set_scale(spec["scale"]))
        if spec["voltage_param"]:
            # Needs the battery coefficient: the hub reads 0xE003 with the slow controller
            cg.add(var.set_voltage_param(True))
            cg.add(hub.require_coefficient())
        if spec["calc"] is not None:
            cg.add(var.set_calc_mode(CALC_MODES[spec["calc"]]))
        register_item(hub, var, spec)
