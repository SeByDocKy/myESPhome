import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_MODE,
    ENTITY_CATEGORY_CONFIG,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_SECOND,
    UNIT_VOLT,
)

from .. import CHANNELS, CONF_JSY1088_ID, JSY1088_PLATFORM_SCHEMA, jsy1088_ns

DEPENDENCIES = ["jsy1088"]

Jsy1088Number = jsy1088_ns.class_("Jsy1088Number", number.Number)
Jsy1088AddressNumber = jsy1088_ns.class_("Jsy1088AddressNumber", number.Number)

CONF_NOISE_CURRENT = "noise_current"
CONF_MODBUS_ADDRESS = "modbus_address"

# key: (register of channel 1, register of channel 2, scale, signed, min, max, step, unit, icon)
# The manual gives no range: the limits below are chosen from the meter specifications.
CHANNEL_NUMBERS = {
    "voltage_ratio": (0x0023, 0x002C, 1, False, 1, 1000, 1, None, "mdi:swap-horizontal"),
    "current_ratio": (0x0024, 0x002D, 1, False, 1, 1000, 1, None, "mdi:swap-horizontal"),
    "voltage_limit": (0x0025, 0x002E, 0.1, False, 0, 300, 0.1, UNIT_VOLT, "mdi:flash-alert"),
    "voltage_alarm_delay": (0x0026, 0x002F, 0.1, False, 0, 600, 0.1, UNIT_SECOND, "mdi:timer-outline"),
    "current_limit": (0x0027, 0x0030, 0.1, False, 0, 600, 0.1, UNIT_AMPERE, "mdi:current-ac"),
    "current_alarm_delay": (0x0028, 0x0031, 0.1, False, 0, 600, 0.1, UNIT_SECOND, "mdi:timer-outline"),
    "temperature_limit": (0x0029, 0x0032, 0.01, True, -40, 150, 0.5, UNIT_CELSIUS, "mdi:thermometer-alert"),
    "temperature_alarm_delay": (0x002A, 0x0033, 0.1, False, 0, 600, 0.1, UNIT_SECOND, "mdi:timer-outline"),
}


def _schema(cls, unit=None, icon=None):
    kwargs = {"entity_category": ENTITY_CATEGORY_CONFIG, "icon": icon}
    if unit is not None:
        kwargs["unit_of_measurement"] = unit
    return number.number_schema(cls, **kwargs).extend(
        {cv.Optional(CONF_MODE, default="BOX"): cv.enum(number.NUMBER_MODES, upper=True)}
    )


CONFIG_SCHEMA = JSY1088_PLATFORM_SCHEMA.extend(
    {
        **{
            cv.Optional(f"{key}{ch}"): _schema(Jsy1088Number, spec[7], spec[8])
            for ch in CHANNELS
            for key, spec in CHANNEL_NUMBERS.items()
        },
        cv.Optional(CONF_NOISE_CURRENT): _schema(Jsy1088Number, UNIT_AMPERE, "mdi:current-ac"),
        cv.Optional(CONF_MODBUS_ADDRESS): _schema(Jsy1088AddressNumber, None, "mdi:identifier"),
    }
)


async def _new_setting(hub, conf, register, scale, signed, minimum, maximum, step):
    var = await number.new_number(conf, min_value=minimum, max_value=maximum, step=step)
    await cg.register_parented(var, hub)
    cg.add(var.set_register(register))
    cg.add(var.set_scale(scale))
    cg.add(var.set_signed(signed))
    cg.add(hub.set_number(var))
    cg.add(hub.require_settings())


async def to_code(config):
    hub = await cg.get_variable(config[CONF_JSY1088_ID])
    for ch in CHANNELS:
        for key, spec in CHANNEL_NUMBERS.items():
            if conf := config.get(f"{key}{ch}"):
                await _new_setting(hub, conf, spec[ch - 1], *spec[2:7])
    if conf := config.get(CONF_NOISE_CURRENT):
        await _new_setting(hub, conf, 0x0021, 0.001, False, 0, 1, 0.001)
    if conf := config.get(CONF_MODBUS_ADDRESS):
        var = await number.new_number(conf, min_value=1, max_value=247, step=1)
        await cg.register_parented(var, hub)
        cg.add(hub.set_address_number(var))
