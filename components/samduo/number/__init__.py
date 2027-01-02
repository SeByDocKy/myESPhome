import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number
from esphome.const import DEVICE_CLASS_POWER, UNIT_WATT

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA, samduo_ns

DEPENDENCIES = ["samduo"]

SamduoPowerNumber = samduo_ns.class_("SamduoPowerNumber", number.Number)

CONF_POWER_SETPOINT = "power_setpoint"

CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(CONF_POWER_SETPOINT): number.number_schema(
            SamduoPowerNumber,
            device_class=DEVICE_CLASS_POWER,
            unit_of_measurement=UNIT_WATT,
            icon="mdi:swap-vertical",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    if CONF_POWER_SETPOINT in config:
        # The real range (max_discharge_power / max_charge_power) is applied by the hub in setup().
        var = await number.new_number(config[CONF_POWER_SETPOINT], min_value=-2600.0, max_value=2600.0, step=1.0)
        await cg.register_parented(var, hub)
        cg.add(hub.set_power_number(var))
