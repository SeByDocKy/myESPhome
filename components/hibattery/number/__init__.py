import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_MODE, DEVICE_CLASS_POWER, ENTITY_CATEGORY_CONFIG, UNIT_WATT
from esphome.core import CORE

from .. import CONF_HIBATTERY_ID, CONF_MAX_POWER, HiBatteryHub, hibattery_ns

DEPENDENCIES = ["hibattery"]

HiBatteryNumber = hibattery_ns.class_("HiBatteryNumber", number.Number, cg.Component, cg.Parented.template(HiBatteryHub))
NumberKind = hibattery_ns.enum("NumberKind", True)

CONF_POWER_SETPOINT = "power_setpoint"
CONF_MAX_OUTPUT_POWER = "max_output_power"

# config key -> (NumberKind member, signed range, default mode, icon, entity category)
NUMBERS = {
    # positive = charge, negative = discharge
    CONF_POWER_SETPOINT: ("POWER_SETPOINT", True, "BOX", "mdi:battery-sync", None),
    CONF_MAX_OUTPUT_POWER: ("MAX_OUTPUT_POWER", False, "BOX", "mdi:speedometer", ENTITY_CATEGORY_CONFIG),
}


def _schema(mode, icon, category):
    kwargs = dict(unit_of_measurement=UNIT_WATT, device_class=DEVICE_CLASS_POWER, icon=icon)
    if category is not None:
        kwargs["entity_category"] = category
    return number.number_schema(HiBatteryNumber, **kwargs).extend(
        {cv.Optional(CONF_MODE, default=mode): cv.enum(number.NUMBER_MODES, upper=True)}
    )


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_HIBATTERY_ID): cv.use_id(HiBatteryHub),
        **{cv.Optional(key): _schema(mode, icon, cat) for key, (_k, _s, mode, icon, cat) in NUMBERS.items()},
    }
)


def _max_power(hub_id):
    for hub in CORE.config.get("hibattery", []):
        if hub[CONF_ID].id == hub_id.id:
            return float(hub[CONF_MAX_POWER])
    raise ValueError(f"hibattery hub '{hub_id.id}' not found")


async def to_code(config):
    hub = await cg.get_variable(config[CONF_HIBATTERY_ID])
    max_power = _max_power(config[CONF_HIBATTERY_ID])
    for key, (kind, signed, _mode, _icon, _cat) in NUMBERS.items():
        if key in config:
            var = await number.new_number(
                config[key], min_value=-max_power if signed else 0.0, max_value=max_power, step=1.0
            )
            await cg.register_component(var, config[key])
            await cg.register_parented(var, hub)
            cg.add(var.set_kind(getattr(NumberKind, kind)))
            cg.add(hub.set_number(getattr(NumberKind, kind), var))
