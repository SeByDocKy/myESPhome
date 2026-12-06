import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv

from .. import (
    CONF_SRNE_ID,
    SRNE_PLATFORM_SCHEMA,
    configure_item,
    entity_kwargs,
    register_item,
    srne_ns,
)
from ..registers import SWITCHES

DEPENDENCIES = ["srne"]

SrneSwitch = srne_ns.class_("SrneSwitch", switch.Switch, cg.Component)
SwitchKind = srne_ns.enum("SwitchKind", True)

KINDS = {
    "relay": SwitchKind.RELAY,
    "manual": SwitchKind.MANUAL_LOAD,
}

CONFIG_SCHEMA = SRNE_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(key): switch.switch_schema(SrneSwitch, **entity_kwargs(spec, "icon", "entity_category"))
        for key, spec in SWITCHES.items()
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SRNE_ID])

    for key, conf in config.items():
        if key not in SWITCHES:
            continue
        spec = SWITCHES[key]
        var = await switch.new_switch(conf)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)

        configure_item(
            var, {"register": spec["register"], "count": 1, "vtype": "U_WORD", "mask": spec["mask"], "sign": 0}
        )
        cg.add(var.set_kind(KINDS[spec["kind"]]))
        if spec["kind"] == "manual":
            # The previous load working mode (0xE01D) is restored when the load is switched off
            cg.add(hub.require_load_mode())
        register_item(hub, var, spec)
