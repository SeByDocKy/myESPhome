import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv

from .. import CONF_VEBUS_ID, VEBusComponent, vebus_ns

DEPENDENCIES = ["vebus"]

VEBusForceStateButton = vebus_ns.class_(
    "VEBusForceStateButton", button.Button, cg.Parented.template(VEBusComponent)
)

# Action of the VE.Bus device state command, icon
BUTTONS = {
    "force_absorption": (2, "mdi:battery-charging-high"),
    "force_float": (3, "mdi:battery-charging-100"),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_VEBUS_ID): cv.use_id(VEBusComponent),
        **{
            cv.Optional(key): button.button_schema(VEBusForceStateButton, icon=icon)
            for key, (_, icon) in BUTTONS.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_VEBUS_ID])
    for key, (action, _) in BUTTONS.items():
        if conf := config.get(key):
            btn = await button.new_button(conf)
            await cg.register_parented(btn, hub)
            cg.add(btn.set_action(action))
            cg.add(getattr(hub, f"set_{key}_button")(btn))
