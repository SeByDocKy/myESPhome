import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv

from .. import (
    CONF_SRNE_ID,
    SRNE_PLATFORM_SCHEMA,
    configure_item,
    entity_kwargs,
    register_item,
    srne_ns,
)
from ..registers import SELECTS

DEPENDENCIES = ["srne"]

SrneSelect = srne_ns.class_("SrneSelect", select.Select, cg.Component)

CONFIG_SCHEMA = SRNE_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): select.select_schema(SrneSelect, **entity_kwargs(spec, "icon", "entity_category"))
        for key, spec in SELECTS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SRNE_ID])

    for key, conf in config.items():
        if key not in SELECTS:
            continue
        spec = SELECTS[key]
        # Options in register value order: the n-th option maps to the n-th value
        options = sorted(spec["options"].items(), key=lambda item: item[1])
        var = await select.new_select(conf, options=[name for name, _ in options])
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)

        configure_item(
            var, {"register": spec["register"], "count": 1, "vtype": "U_WORD", "mask": spec["mask"], "sign": 0}
        )
        for _, value in options:
            cg.add(var.add_value(value))
        if spec.get("voltage_setting"):
            cg.add(var.set_voltage_setting(True))
            # The low byte of 0xE003 (recognized voltage) is written back unchanged
            cg.add(hub.require_coefficient())
        register_item(hub, var, spec)
