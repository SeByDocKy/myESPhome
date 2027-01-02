import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number
from esphome.const import (
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_POWER,
    ENTITY_CATEGORY_CONFIG,
    UNIT_PERCENT,
    UNIT_WATT,
)

from .. import CONF_DUALPIDPLUG_ID, DualPidPlug, dualpidplug_ns

DEPENDENCIES = ["dualpidplug"]

DualPidPlugNumber = dualpidplug_ns.class_("DualPidPlugNumber", number.Number, cg.Component)
Param = dualpidplug_ns.enum("Param")

POWER = {"unit_of_measurement": UNIT_WATT, "device_class": DEVICE_CLASS_POWER}
SOC = {"unit_of_measurement": UNIT_PERCENT, "device_class": DEVICE_CLASS_BATTERY}

# key: (enum, min, max, step, schema arguments)
# max = None: the max_charging_power / max_discharging_power of the hub
NUMBERS = {
    "setpoint": ("PARAM_SETPOINT", -1000, 1000, 5, {**POWER, "icon": "mdi:target"}),
    "kp": ("PARAM_KP", 0, 2, 0.01, {"icon": "mdi:alpha-p-circle-outline"}),
    "ki": ("PARAM_KI", 0, 2, 0.005, {"icon": "mdi:alpha-i-circle-outline"}),
    "kd": ("PARAM_KD", 0, 5, 0.01, {"icon": "mdi:alpha-d-circle-outline"}),
    "min_charging_power": ("PARAM_MIN_CHARGING_POWER", 0, 500, 1, {**POWER, "icon": "mdi:battery-arrow-up-outline"}),
    "max_charging_power": ("PARAM_MAX_CHARGING_POWER", 0, None, 10, {**POWER, "icon": "mdi:battery-arrow-up"}),
    "min_discharging_power": (
        "PARAM_MIN_DISCHARGING_POWER", 0, 500, 1, {**POWER, "icon": "mdi:battery-arrow-down-outline"}),
    "max_discharging_power": (
        "PARAM_MAX_DISCHARGING_POWER", 0, None, 10, {**POWER, "icon": "mdi:battery-arrow-down"}),
    "self_consumption": ("PARAM_SELF_CONSUMPTION", 0, 200, 1, {**POWER, "icon": "mdi:power-sleep"}),
    "delta_idle_charging": ("PARAM_DELTA_IDLE_CHARGING", 0, 500, 1, {**POWER, "icon": "mdi:arrow-expand-up"}),
    "delta_idle_discharging": (
        "PARAM_DELTA_IDLE_DISCHARGING", 0, 500, 1, {**POWER, "icon": "mdi:arrow-expand-down"}),
    "min_soc": ("PARAM_MIN_SOC", 0, 100, 1, {**SOC, "icon": "mdi:battery-low"}),
    "max_soc": ("PARAM_MAX_SOC", 0, 100, 1, {**SOC, "icon": "mdi:battery-high"}),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUALPIDPLUG_ID): cv.use_id(DualPidPlug),
        **{
            cv.Optional(key): number.number_schema(
                DualPidPlugNumber, entity_category=ENTITY_CATEGORY_CONFIG, **kwargs
            ).extend(cv.COMPONENT_SCHEMA)
            for key, (_param, _lo, _hi, _step, kwargs) in NUMBERS.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_DUALPIDPLUG_ID])
    for key, (param, lo, hi, step, _kwargs) in NUMBERS.items():
        if key not in config:
            continue
        conf = config[key]
        # The maximum of the max powers is lowered to the hub limit at run time
        var = await number.new_number(conf, min_value=lo, max_value=20000 if hi is None else hi, step=step)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)
        cg.add(var.set_param(getattr(Param, param)))
        cg.add(hub.set_number(getattr(Param, param), var))
