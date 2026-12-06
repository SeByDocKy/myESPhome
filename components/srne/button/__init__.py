import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv

from .. import (
    CONF_SRNE_ID,
    SRNE_PLATFORM_SCHEMA,
    entity_kwargs,
    srne_ns,
)
from ..registers import BUTTONS

DEPENDENCIES = ["srne"]

SrneButton = srne_ns.class_("SrneButton", button.Button)
ButtonKind = srne_ns.enum("ButtonKind", True)

KINDS = {
    "refresh": ButtonKind.REFRESH,
    "load_on": ButtonKind.LOAD_ON,
    "load_off": ButtonKind.LOAD_OFF,
}

CONFIG_SCHEMA = SRNE_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): button.button_schema(SrneButton, **entity_kwargs(spec, "icon", "entity_category"))
        for key, spec in BUTTONS.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SRNE_ID])

    for key, conf in config.items():
        if key not in BUTTONS:
            continue
        spec = BUTTONS[key]
        var = await button.new_button(conf)
        await cg.register_parented(var, hub)

        cg.add(var.set_kind(KINDS[spec["kind"]]))
        if spec["kind"] in ("load_on", "load_off"):
            # The previous load working mode (0xE01D) is restored when the load is switched off
            cg.add(hub.require_load_mode())
