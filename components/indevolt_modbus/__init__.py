"""Indevolt batteries over Modbus (SolidFlex / PowerFlex 2000, 3000 and SolidFlex 1200).

Native ESPHome component: a hub (`indevolt_modbus:`) plus the sensor / binary_sensor / text_sensor / number / switch /
select platforms. It sits on top of the ESPHome `modbus` bus and `modbus_controller` (declared in the YAML), which
poll the battery over Modbus TCP (`tcp_uart` + `modbus_tcp_uart`; the RS485 port of the battery is not supported by
the firmware yet). The register table in registers.py comes from the official INDEVOLT documentation.

This component is independent of the `indevolt` one, which talks to the HTTP "OpenData" API of the battery.
"""

from __future__ import annotations

import esphome.codegen as cg
from esphome.components import modbus_controller, sensor
from esphome.components.modbus_controller import CONF_MODBUS_CONTROLLER_ID
import esphome.config_validation as cv
from esphome.const import CONF_ID

from .registers import REGISTERS

CODEOWNERS = ["@SeByDocKy"]
AUTO_LOAD = ["modbus_controller"]
DEPENDENCIES = ["modbus_controller"]
MULTI_CONF = True

DOMAIN = "indevolt_modbus"

indevolt_modbus_ns = cg.esphome_ns.namespace("indevolt_modbus")
IndevoltModbusHub = indevolt_modbus_ns.class_("IndevoltModbusHub", cg.Component)

CONF_INDEVOLT_MODBUS_ID = "indevolt_modbus_id"
CONF_SLOW_MODBUS_CONTROLLER_ID = "slow_modbus_controller_id"
CONF_POWER_GRID = "power_grid"
CONF_POWER_GRID_INVERT = "power_grid_invert"
CONF_POWER_GRID_ENABLE_METER = "power_grid_enable_meter"

ModbusController = modbus_controller.ModbusController

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(IndevoltModbusHub),
        # The modbus_controller (address of the battery, update_interval, retries...) that polls the battery
        cv.Required(CONF_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
        # Optional second modbus_controller with the same address and a slower update_interval: the slow-changing
        # entities (energy totals, versions, serial numbers, settings...) are polled by it instead of the main one.
        cv.Optional(CONF_SLOW_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
        # Optional id of a sensor running on this ESP32 (a Shelly, a JSY, a teleinfo...) giving the grid power in W
        # (positive = import). Its value is written straight to the meter register of the battery (1247), at every
        # new value of the sensor, without going through Home Assistant nor the `meter_power` number.
        cv.Optional(CONF_POWER_GRID): cv.use_id(sensor.Sensor),
        # Reverse the sign if the battery turns out to expect positive = export
        cv.Optional(CONF_POWER_GRID_INVERT, default=False): cv.boolean,
        # Write MeterState = 1 (meter connected) before the first value, after every reconnection
        cv.Optional(CONF_POWER_GRID_ENABLE_METER, default=True): cv.boolean,
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    controller = await cg.get_variable(config[CONF_MODBUS_CONTROLLER_ID])
    cg.add(var.set_controller(controller))
    if CONF_SLOW_MODBUS_CONTROLLER_ID in config:
        slow = await cg.get_variable(config[CONF_SLOW_MODBUS_CONTROLLER_ID])
        cg.add(var.set_slow_controller(slow))
    if CONF_POWER_GRID in config:
        grid = await cg.get_variable(config[CONF_POWER_GRID])
        cg.add(var.set_power_grid_sensor(grid))
        cg.add(var.set_power_grid_invert(config[CONF_POWER_GRID_INVERT]))
        cg.add(var.set_power_grid_enable_meter(config[CONF_POWER_GRID_ENABLE_METER]))


# ---------------------------------------------------------------------------
# Helpers shared by the platforms
# ---------------------------------------------------------------------------

# Every platform block declares `indevolt_modbus_id:` pointing at the hub declared in the top-level block.
INDEVOLT_MODBUS_PLATFORM_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_INDEVOLT_MODBUS_ID): cv.use_id(IndevoltModbusHub),
    }
)


def is_slow(spec):
    """True for an entity of the slow polling class (polled by the slow controller when there is one)."""
    return spec.get("scan", "high") == "low"


def specs(platform):
    """The register specifications of a platform: key -> spec."""
    return REGISTERS[platform]


def entity_kwargs(spec, *names):
    """Keyword arguments of the *_schema() helpers taken from a register spec (absent values are left out)."""
    mapping = {
        "unit_of_measurement": spec.get("unit"),
        "icon": spec.get("icon"),
        "entity_category": spec.get("category"),
        "device_class": spec.get("device_class"),
        "state_class": spec.get("state_class"),
        "accuracy_decimals": spec.get("precision", 0),
    }
    return {n: mapping[n] for n in names if mapping[n] is not None}
