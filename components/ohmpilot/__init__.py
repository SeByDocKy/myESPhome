"""Fronius Ohmpilot solar heating-rod controller driven over Modbus (RTU / RS485, or Modbus TCP).

The ESP32 takes the place of the Fronius inverter: it writes the power set point to the Ohmpilot, sends it the
time, and reads its measurements back. The component sits on top of the ESPHome `modbus` bus and
`modbus_controller` (declared in the YAML), whatever the transport under the bus.
"""

import esphome.codegen as cg
from esphome.components import modbus_controller, time as time_
from esphome.components.modbus_controller import CONF_MODBUS_CONTROLLER_ID
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_TIME_ID

CODEOWNERS = ["@SeByDocKy"]
AUTO_LOAD = ["modbus_controller"]
DEPENDENCIES = ["modbus_controller"]
MULTI_CONF = True

CONF_OHMPILOT_ID = "ohmpilot_id"
CONF_INFO_MODBUS_CONTROLLER_ID = "info_modbus_controller_id"
CONF_MAX_POWER = "max_power"
CONF_SETPOINT_INTERVAL = "setpoint_interval"
CONF_TIME_SYNC_INTERVAL = "time_sync_interval"
CONF_COMMAND_TIMEOUT = "command_timeout"
CONF_TEMPERATURE_HYSTERESIS = "temperature_hysteresis"

ohmpilot_ns = cg.esphome_ns.namespace("ohmpilot")
OhmpilotHub = ohmpilot_ns.class_("OhmpilotHub", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(OhmpilotHub),
        cv.Required(CONF_MODBUS_CONTROLLER_ID): cv.use_id(modbus_controller.ModbusController),
        # Optional slower controller (same address) for the identification block
        cv.Optional(CONF_INFO_MODBUS_CONTROLLER_ID): cv.use_id(modbus_controller.ModbusController),
        # Without a time source no time is sent and the Ohmpilot reports error 925
        cv.Optional(CONF_TIME_ID): cv.use_id(time_.RealTimeClock),
        # Rated power of the heating element(s): upper bound of every set point
        cv.Required(CONF_MAX_POWER): cv.int_range(min=100, max=9000),
        # The GEN24 inverter writes every ~2 s; without writes the Ohmpilot reports error 926
        cv.Optional(CONF_SETPOINT_INTERVAL, default="2s"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(seconds=1), max=cv.TimePeriod(seconds=20)),
        ),
        cv.Optional(CONF_TIME_SYNC_INTERVAL, default="1h"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(minutes=1), max=cv.TimePeriod(hours=12)),
        ),
        # Force 0 W when no new set point was received for this long (0s: disabled)
        cv.Optional(CONF_COMMAND_TIMEOUT, default="0s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_TEMPERATURE_HYSTERESIS, default=2.0): cv.float_range(min=0.5, max=20.0),
    }
)

OHMPILOT_PLATFORM_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_OHMPILOT_ID): cv.use_id(OhmpilotHub),
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    controller = await cg.get_variable(config[CONF_MODBUS_CONTROLLER_ID])
    cg.add(var.set_controller(controller))
    if CONF_INFO_MODBUS_CONTROLLER_ID in config:
        info = await cg.get_variable(config[CONF_INFO_MODBUS_CONTROLLER_ID])
        cg.add(var.set_info_controller(info))
    if CONF_TIME_ID in config:
        clock = await cg.get_variable(config[CONF_TIME_ID])
        cg.add(var.set_time(clock))

    cg.add(var.set_max_power(config[CONF_MAX_POWER]))
    cg.add(var.set_setpoint_interval(config[CONF_SETPOINT_INTERVAL]))
    cg.add(var.set_time_sync_interval(config[CONF_TIME_SYNC_INTERVAL]))
    cg.add(var.set_command_timeout(config[CONF_COMMAND_TIMEOUT]))
    cg.add(var.set_temperature_hysteresis(config[CONF_TEMPERATURE_HYSTERESIS]))
