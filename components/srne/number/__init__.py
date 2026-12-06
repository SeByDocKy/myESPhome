import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import CONF_MODE

from .. import (
    CONF_SRNE_ID,
    SRNE_PLATFORM_SCHEMA,
    configure_item,
    entity_kwargs,
    register_item,
    srne_ns,
)
from ..registers import NUMBERS

DEPENDENCIES = ["srne"]

SrneNumber = srne_ns.class_("SrneNumber", number.Number, cg.Component)

CONFIG_SCHEMA = SRNE_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): number.number_schema(
            SrneNumber,
            **entity_kwargs(spec, "unit_of_measurement", "icon", "entity_category", "device_class"),
        ).extend(
            {
                cv.Optional(CONF_MODE, default="SLIDER"): cv.enum(number.NUMBER_MODES, upper=True),
            }
        )
        for key, spec in NUMBERS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SRNE_ID])

    for key, conf in config.items():
        if key not in NUMBERS:
            continue
        spec = NUMBERS[key]
        var = await number.new_number(
            conf,
            min_value=spec["min"],
            max_value=spec["max"],
            step=spec["step"],
        )
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)

        configure_item(var, {"register": spec["register"], "count": 1, "vtype": "U_WORD", "mask": 0xFFFF, "sign": 0})
        cg.add(var.set_scale(spec["scale"]))
        if spec["voltage_param"]:
            # Limits of a 12 V battery, multiplied by the battery coefficient. The ten voltage parameters are written
            # together, so the hub reads all of them (and 0xE003, for the coefficient) with the slow controller.
            cg.add(var.set_voltage_param(spec["min"], spec["max"]))
            cg.add(hub.require_voltage_params())
        register_item(hub, var, spec)
