import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_MAX_VALUE,
    CONF_MIN_VALUE,
    CONF_STEP,
    DEVICE_CLASS_CURRENT,
    ENTITY_CATEGORY_CONFIG,
    UNIT_AMPERE,
)

from .. import CONF_MULTIRS_ID, MultiRS, multirs_ns

DEPENDENCIES = ["multirs"]

MultiRSNumber = multirs_ns.class_("MultiRSNumber", number.Number, cg.Parented.template(MultiRS))

# key -> (NumberKind value, default step, schema). The numeric kinds mirror the C++ enum NumberKind in multirs.h.
NUMBERS = {
    # AC input 1 current limit: register 0x0214 (remote), shown from 0x0210 (active), un16 in units of 0.1 A
    "ac_in_current_limit": (
        0, 0.1,
        dict(unit_of_measurement=UNIT_AMPERE, device_class=DEVICE_CLASS_CURRENT,
             entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:current-ac"),
    ),
}


def _number_schema(cls, step, **kwargs):
    # min_value / max_value are mandatory on purpose: they are YOUR limits (e.g. your breaker / generator). The
    # component also refuses anything outside the min..max range reported by the device, and never sends 0.
    return number.number_schema(cls, **kwargs).extend(
        {
            cv.Required(CONF_MIN_VALUE): cv.float_,
            cv.Required(CONF_MAX_VALUE): cv.float_,
            cv.Optional(CONF_STEP, default=step): cv.positive_float,
        }
    )


def _validate_bounds(config):
    for key in NUMBERS:
        if key in config and config[key][CONF_MIN_VALUE] >= config[key][CONF_MAX_VALUE]:
            raise cv.Invalid(f"{key}: min_value must be lower than max_value")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(CONF_MULTIRS_ID): cv.use_id(MultiRS),
            **{
                cv.Optional(key): _number_schema(MultiRSNumber, step, **kwargs)
                for key, (_, step, kwargs) in NUMBERS.items()
            },
        }
    ),
    _validate_bounds,
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_MULTIRS_ID])
    for key, (kind, _, _) in NUMBERS.items():
        if key in config:
            conf = config[key]
            var = await number.new_number(
                conf,
                min_value=conf[CONF_MIN_VALUE],
                max_value=conf[CONF_MAX_VALUE],
                step=conf[CONF_STEP],
            )
            await cg.register_parented(var, config[CONF_MULTIRS_ID])
            cg.add(var.set_kind(kind))
            cg.add(hub.register_number(var))
