import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_DUALPIDPLUG_ID, DualPidPlug, dualpidplug_ns

DEPENDENCIES = ["dualpidplug"]

DualPidPlugSwitch = dualpidplug_ns.class_("DualPidPlugSwitch", switch.Switch, cg.Component)
Option = dualpidplug_ns.enum("Option")

# key: (enum, default restore mode, icon)
SWITCHES = {
    "activation": ("OPTION_ACTIVATION", "RESTORE_DEFAULT_OFF", "mdi:power"),
    "manual_override": ("OPTION_MANUAL_OVERRIDE", "RESTORE_DEFAULT_OFF", "mdi:hand-back-right"),
    "pid_mode": ("OPTION_PID_MODE", "RESTORE_DEFAULT_OFF", "mdi:function-variant"),
    "allow_charging": ("OPTION_ALLOW_CHARGING", "RESTORE_DEFAULT_ON", "mdi:battery-plus"),
    "allow_discharging": ("OPTION_ALLOW_DISCHARGING", "RESTORE_DEFAULT_ON", "mdi:battery-minus"),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUALPIDPLUG_ID): cv.use_id(DualPidPlug),
        **{
            cv.Optional(key): switch.switch_schema(
                DualPidPlugSwitch,
                default_restore_mode=restore,
                icon=icon,
                entity_category=ENTITY_CATEGORY_CONFIG,
            ).extend(cv.COMPONENT_SCHEMA)
            for key, (_option, restore, icon) in SWITCHES.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_DUALPIDPLUG_ID])
    for key, (option, _restore, _icon) in SWITCHES.items():
        if key not in config:
            continue
        conf = config[key]
        var = await switch.new_switch(conf)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)
        cg.add(var.set_option(getattr(Option, option)))
