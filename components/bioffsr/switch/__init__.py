import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import DEVICE_CLASS_SWITCH, ENTITY_CATEGORY_CONFIG

from .. import CONF_BIOFFSR_ID, BIOFFSRComponent, bioffsr_ns

DEPENDENCIES = ["bioffsr"]

BioffsrSwitch = bioffsr_ns.class_("BioffsrSwitch", switch.Switch, cg.Component)
SwitchKind = bioffsr_ns.enum("SwitchKind", True)

CONF_ACTIVATION = "activation"
CONF_MANUAL_OVERRIDE = "manual_override"
CONF_PID_MODE = "pid_mode"
CONF_REVERSE = "reverse"
CONF_OUTPUT_NEVER_ZERO = "output_never_zero"
CONF_OUTPUT1_ENABLE = "output1_enable"
CONF_OUTPUT2_ENABLE = "output2_enable"

SWITCHES = {
    CONF_ACTIVATION: SwitchKind.ACTIVATION,
    CONF_MANUAL_OVERRIDE: SwitchKind.MANUAL_OVERRIDE,
    CONF_PID_MODE: SwitchKind.PID_MODE,
    CONF_REVERSE: SwitchKind.REVERSE,
    CONF_OUTPUT_NEVER_ZERO: SwitchKind.OUTPUT_NEVER_ZERO,
    CONF_OUTPUT1_ENABLE: SwitchKind.OUTPUT1_ENABLE,
    CONF_OUTPUT2_ENABLE: SwitchKind.OUTPUT2_ENABLE,
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BIOFFSR_ID): cv.use_id(BIOFFSRComponent),
        **{
            cv.Optional(key): switch.switch_schema(
                BioffsrSwitch,
                device_class=DEVICE_CLASS_SWITCH,
                entity_category=ENTITY_CATEGORY_CONFIG,
            ).extend(cv.COMPONENT_SCHEMA)
            for key in SWITCHES
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BIOFFSR_ID])
    for key, kind in SWITCHES.items():
        if conf := config.get(key):
            var = await switch.new_switch(conf)
            await cg.register_component(var, conf)
            await cg.register_parented(var, hub)
            cg.add(var.set_kind(kind))
