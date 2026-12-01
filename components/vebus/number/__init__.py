import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_MAX_VALUE,
    CONF_MIN_VALUE,
    CONF_STEP,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_POWER,
    UNIT_AMPERE,
    UNIT_WATT,
)

from .. import CONF_VEBUS_ID, VEBusComponent, vebus_ns

DEPENDENCIES = ["vebus"]

CONF_ESS_SETPOINT = "ess_setpoint"
CONF_AC_INPUT_CURRENT_LIMIT = "ac_input_current_limit"

VEBusEssSetpointNumber = vebus_ns.class_(
    "VEBusEssSetpointNumber", number.Number, cg.Parented.template(VEBusComponent)
)
VEBusAcInputLimitNumber = vebus_ns.class_(
    "VEBusAcInputLimitNumber", number.Number, cg.Parented.template(VEBusComponent)
)


def _number(class_, unit, device_class, icon, min_value, max_value, step):
    return number.number_schema(
        class_, unit_of_measurement=unit, device_class=device_class, icon=icon
    ).extend(
        {
            cv.Optional(CONF_MIN_VALUE, default=min_value): cv.float_,
            cv.Optional(CONF_MAX_VALUE, default=max_value): cv.float_,
            cv.Optional(CONF_STEP, default=step): cv.positive_float,
        }
    )


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_VEBUS_ID): cv.use_id(VEBusComponent),
        # Positive: charge (power taken from AC input), negative: feed back
        cv.Optional(CONF_ESS_SETPOINT): _number(
            VEBusEssSetpointNumber,
            UNIT_WATT,
            DEVICE_CLASS_POWER,
            "mdi:transmission-tower",
            -1000,
            1000,
            10,
        ),
        cv.Optional(CONF_AC_INPUT_CURRENT_LIMIT): _number(
            VEBusAcInputLimitNumber,
            UNIT_AMPERE,
            DEVICE_CLASS_CURRENT,
            "mdi:current-ac",
            0,
            50,
            0.1,
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_VEBUS_ID])
    for key in (CONF_ESS_SETPOINT, CONF_AC_INPUT_CURRENT_LIMIT):
        if conf := config.get(key):
            num = await number.new_number(
                conf,
                min_value=conf[CONF_MIN_VALUE],
                max_value=conf[CONF_MAX_VALUE],
                step=conf[CONF_STEP],
            )
            await cg.register_parented(num, hub)
            cg.add(getattr(hub, f"set_{key}_number")(num))
