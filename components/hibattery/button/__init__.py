import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_RESTART, ENTITY_CATEGORY_CONFIG

from .. import CONF_HIBATTERY_ID, HiBatteryHub, hibattery_ns

DEPENDENCIES = ["hibattery"]

HiBatteryButton = hibattery_ns.class_("HiBatteryButton", button.Button, cg.Component, cg.Parented.template(HiBatteryHub))
ButtonKind = hibattery_ns.enum("ButtonKind", True)

# config key -> (ButtonKind member, schema attributes)
BUTTONS = {
    "reboot": ("REBOOT", dict(device_class=DEVICE_CLASS_RESTART, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:restart")),
    "release_control": ("RELEASE_CONTROL", dict(icon="mdi:remote-off")),
    "send_tou_plan": ("SEND_TOU_PLAN", dict(icon="mdi:calendar-arrow-right")),
    "read_tou_plan": ("READ_TOU_PLAN", dict(icon="mdi:calendar-search")),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_HIBATTERY_ID): cv.use_id(HiBatteryHub),
        **{cv.Optional(key): button.button_schema(HiBatteryButton, **attrs) for key, (_k, attrs) in BUTTONS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_HIBATTERY_ID])
    for key, (kind, _attrs) in BUTTONS.items():
        if key in config:
            var = await button.new_button(config[key])
            await cg.register_component(var, config[key])
            await cg.register_parented(var, hub)
            cg.add(var.set_kind(getattr(ButtonKind, kind)))
