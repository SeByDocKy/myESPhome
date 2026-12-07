import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number
from esphome.const import (
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_CONFIG,
    UNIT_AMPERE,
    UNIT_VOLT,
)

from .. import CONF_BIOFFSR_ID, BIOFFSRComponent, bioffsr_ns

DEPENDENCIES = ["bioffsr"]

ICON_CURRENT_DC = "mdi:current-dc"
ICON_SINE_WAVE = "mdi:sine-wave"
ICON_SCALE_BALANCE = "mdi:scale-balance"

BioffsrNumber = bioffsr_ns.class_("BioffsrNumber", number.Number, cg.Component)
NumberKind = bioffsr_ns.enum("NumberKind", True)

CONF_CHARGING_SETPOINT = "charging_setpoint"
CONF_ABSORBING_SETPOINT = "absorbing_setpoint"
CONF_FLOATING_SETPOINT = "floating_setpoint"
CONF_STARTING_BATTERY_VOLTAGE = "starting_battery_voltage"
CONF_CHARGED_BATTERY_VOLTAGE = "charged_battery_voltage"
CONF_DISCHARGED_BATTERY_VOLTAGE = "discharged_battery_voltage"
CONF_KP = "kp"
CONF_KI = "ki"
CONF_KD = "kd"
CONF_OUTPUT_MIN = "output_min"
CONF_OUTPUT_MAX = "output_max"
CONF_OUTPUT_RESTART = "output_restart"
CONF_WEIGHT = "weight"

_CURRENT = {"device_class": DEVICE_CLASS_CURRENT, "icon": ICON_CURRENT_DC, "unit_of_measurement": UNIT_AMPERE}
_VOLTAGE = {"device_class": DEVICE_CLASS_VOLTAGE, "icon": ICON_SINE_WAVE, "unit_of_measurement": UNIT_VOLT}

# key: (kind, min, max, step, schema options)
NUMBERS = {
    CONF_CHARGING_SETPOINT: (NumberKind.CHARGING_SETPOINT, 0.0, 50.0, 0.2, _CURRENT),
    CONF_ABSORBING_SETPOINT: (NumberKind.ABSORBING_SETPOINT, 0.0, 20.0, 0.2, _CURRENT),
    CONF_FLOATING_SETPOINT: (NumberKind.FLOATING_SETPOINT, -2.0, 2.0, 0.2, _CURRENT),
    CONF_STARTING_BATTERY_VOLTAGE: (NumberKind.STARTING_BATTERY_VOLTAGE, 50.0, 60.0, 0.1, _VOLTAGE),
    CONF_CHARGED_BATTERY_VOLTAGE: (NumberKind.CHARGED_BATTERY_VOLTAGE, 50.0, 60.0, 0.1, _VOLTAGE),
    CONF_DISCHARGED_BATTERY_VOLTAGE: (NumberKind.DISCHARGED_BATTERY_VOLTAGE, 50.0, 60.0, 0.1, _VOLTAGE),
    CONF_KP: (NumberKind.KP, 0.0, 10.0, 0.1, {}),
    CONF_KI: (NumberKind.KI, 0.0, 10.0, 0.1, {}),
    CONF_KD: (NumberKind.KD, 0.0, 10.0, 0.1, {}),
    CONF_OUTPUT_MIN: (NumberKind.OUTPUT_MIN, 0.0, 1.0, 0.01, {}),
    CONF_OUTPUT_MAX: (NumberKind.OUTPUT_MAX, 0.0, 1.0, 0.01, {}),
    CONF_OUTPUT_RESTART: (NumberKind.OUTPUT_RESTART, 0.0, 1.0, 0.01, {}),
    # 0.0: only output1 is regulated, 0.5: both outputs share the demand equally, 1.0: only output2 is regulated
    CONF_WEIGHT: (NumberKind.WEIGHT, 0.0, 1.0, 0.01, {"icon": ICON_SCALE_BALANCE}),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BIOFFSR_ID): cv.use_id(BIOFFSRComponent),
        **{
            cv.Optional(key): number.number_schema(
                BioffsrNumber,
                entity_category=ENTITY_CATEGORY_CONFIG,
                **options,
            ).extend(cv.COMPONENT_SCHEMA)
            for key, (_, _, _, _, options) in NUMBERS.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BIOFFSR_ID])
    for key, (kind, min_value, max_value, step, _) in NUMBERS.items():
        if conf := config.get(key):
            var = await number.new_number(conf, min_value=min_value, max_value=max_value, step=step)
            await cg.register_component(var, conf)
            await cg.register_parented(var, hub)
            cg.add(var.set_kind(kind))
