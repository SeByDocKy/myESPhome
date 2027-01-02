"""dualpidplug: brand independent power regulator for plug & play batteries."""

from esphome import automation
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import output, sensor
from esphome.const import CONF_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = []
AUTO_LOAD = []
MULTI_CONF = True

CONF_DUALPIDPLUG_ID = "dualpidplug_id"
CONF_INPUT_ID = "input_id"
CONF_CHARGING_OUTPUT_ID = "charging_output_id"
CONF_DISCHARGING_OUTPUT_ID = "discharging_output_id"
CONF_BATTERY_SOC_ID = "battery_soc_id"
CONF_MAX_CHARGING_POWER = "max_charging_power"
CONF_MAX_DISCHARGING_POWER = "max_discharging_power"
CONF_METER_TIMEOUT = "meter_timeout"
CONF_IDLE_CONFIRM = "idle_confirm"
CONF_DERIVATIVE_FILTER = "derivative_filter"
CONF_ON_ENGAGE = "on_engage"
CONF_ON_RELEASE = "on_release"

dualpidplug_ns = cg.esphome_ns.namespace("dualpidplug")
DualPidPlug = dualpidplug_ns.class_("DualPidPlug", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(DualPidPlug),
        cv.Required(CONF_INPUT_ID): cv.use_id(sensor.Sensor),
        cv.Required(CONF_CHARGING_OUTPUT_ID): cv.use_id(output.FloatOutput),
        cv.Required(CONF_DISCHARGING_OUTPUT_ID): cv.use_id(output.FloatOutput),
        cv.Optional(CONF_BATTERY_SOC_ID): cv.use_id(sensor.Sensor),
        cv.Required(CONF_MAX_CHARGING_POWER): cv.int_range(min=1, max=20000),
        cv.Required(CONF_MAX_DISCHARGING_POWER): cv.int_range(min=1, max=20000),
        cv.Optional(CONF_METER_TIMEOUT, default="30s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_IDLE_CONFIRM, default="3s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_DERIVATIVE_FILTER, default="2s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_ON_ENGAGE): automation.validate_automation(single=True),
        cv.Optional(CONF_ON_RELEASE): automation.validate_automation(single=True),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_input_sensor(await cg.get_variable(config[CONF_INPUT_ID])))
    cg.add(var.set_charging_output(await cg.get_variable(config[CONF_CHARGING_OUTPUT_ID])))
    cg.add(var.set_discharging_output(await cg.get_variable(config[CONF_DISCHARGING_OUTPUT_ID])))
    if CONF_BATTERY_SOC_ID in config:
        cg.add(var.set_soc_sensor(await cg.get_variable(config[CONF_BATTERY_SOC_ID])))

    cg.add(var.set_power_limits(config[CONF_MAX_CHARGING_POWER], config[CONF_MAX_DISCHARGING_POWER]))
    cg.add(var.set_meter_timeout(config[CONF_METER_TIMEOUT]))
    cg.add(var.set_idle_confirm(config[CONF_IDLE_CONFIRM]))
    cg.add(var.set_derivative_filter(config[CONF_DERIVATIVE_FILTER]))
    # Stable key for the gains stored in flash
    cg.add(var.set_preference_key(str(config[CONF_ID].id)))

    if CONF_ON_ENGAGE in config:
        await automation.build_automation(var.get_engage_trigger(), [], config[CONF_ON_ENGAGE])
    if CONF_ON_RELEASE in config:
        await automation.build_automation(var.get_release_trigger(), [], config[CONF_ON_RELEASE])
