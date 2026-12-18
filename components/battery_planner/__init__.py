"""battery_planner: brand-independent battery planner (dynamic programming over a 24 h horizon).

Drives two outputs (charge, discharge) from a SoC, a battery/PV/grid power measurement, a price
vector and a PV forecast (solar_forecast hub). Power sign convention: battery > 0 = charge,
grid > 0 = import.
"""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import output, sensor, solar_forecast
from esphome.const import CONF_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["solar_forecast"]
AUTO_LOAD = ["sensor", "text_sensor", "binary_sensor", "output"]

CONF_BATTERY_PLANNER_ID = "battery_planner_id"
CONF_CHARGE_OUTPUT = "charge_output"
CONF_DISCHARGE_OUTPUT = "discharge_output"
CONF_SOC_SENSOR = "soc_sensor"
CONF_BATTERY_POWER_SENSOR = "battery_power_sensor"
CONF_PV_POWER_SENSOR = "pv_power_sensor"
CONF_GRID_POWER_SENSOR = "grid_power_sensor"
CONF_PV_FORECAST = "pv_forecast"
CONF_CAPACITY = "capacity"
CONF_MAX_CHARGE_POWER = "max_charge_power"
CONF_MAX_DISCHARGE_POWER = "max_discharge_power"
CONF_SOC_MIN = "soc_min"
CONF_SOC_MAX = "soc_max"
CONF_TERMINAL_VALUE = "terminal_value"
CONF_WEAR_COST = "wear_cost"
CONF_STANDBY_POWER = "standby_power"
CONF_EXPORT_PRICE_RATIO = "export_price_ratio"
CONF_STEP = "step"
CONF_HORIZON_STEPS = "horizon_steps"
CONF_SOC_LEVELS = "soc_levels"
CONF_POWER_LEVELS = "power_levels"
CONF_DEFAULT_PRICE = "default_price"
CONF_GRID_CHARGE_MARGIN = "grid_charge_margin"

battery_planner_ns = cg.esphome_ns.namespace("battery_planner")
BatteryPlanner = battery_planner_ns.class_("BatteryPlanner", cg.PollingComponent)
SolarForecastSource = solar_forecast.SolarForecastSource


def _validate_step(value):
    value = cv.positive_time_period_seconds(value)
    s = int(value.total_seconds)
    if s < 60 or 86400 % s != 0:
        raise cv.Invalid("step must be at least 1 min and divide 24 h exactly (e.g. 15min, 30min, 1h)")
    return value


def _validate(config):
    if config[CONF_SOC_MIN] + 5 > config[CONF_SOC_MAX]:
        raise cv.Invalid("soc_max must be at least 5 points above soc_min")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(BatteryPlanner),
            cv.Required(CONF_CHARGE_OUTPUT): cv.use_id(output.FloatOutput),
            cv.Required(CONF_DISCHARGE_OUTPUT): cv.use_id(output.FloatOutput),
            cv.Required(CONF_SOC_SENSOR): cv.use_id(sensor.Sensor),
            cv.Required(CONF_BATTERY_POWER_SENSOR): cv.use_id(sensor.Sensor),
            cv.Required(CONF_PV_POWER_SENSOR): cv.use_id(sensor.Sensor),
            cv.Required(CONF_GRID_POWER_SENSOR): cv.use_id(sensor.Sensor),
            cv.Optional(CONF_PV_FORECAST): cv.use_id(SolarForecastSource),
            cv.Required(CONF_CAPACITY): cv.float_range(min=0.1, max=1000),
            cv.Required(CONF_MAX_CHARGE_POWER): cv.float_range(min=10),
            cv.Required(CONF_MAX_DISCHARGE_POWER): cv.float_range(min=10),
            cv.Optional(CONF_SOC_MIN, default=10): cv.float_range(min=0, max=50),
            cv.Optional(CONF_SOC_MAX, default=100): cv.float_range(min=50, max=100),
            cv.Optional(CONF_TERMINAL_VALUE, default=0.10): cv.float_range(min=0, max=1),
            cv.Optional(CONF_WEAR_COST, default=0.02): cv.float_range(min=0, max=1),
            cv.Optional(CONF_STANDBY_POWER, default=25): cv.float_range(min=0, max=500),
            cv.Optional(CONF_EXPORT_PRICE_RATIO, default=0.0): cv.float_range(min=0, max=1),
            cv.Optional(CONF_STEP, default="15min"): _validate_step,
            cv.Optional(CONF_HORIZON_STEPS, default=96): cv.int_range(min=8, max=288),
            cv.Optional(CONF_SOC_LEVELS, default=61): cv.int_range(min=11, max=201),
            cv.Optional(CONF_POWER_LEVELS, default=9): cv.int_range(min=3, max=25),
            cv.Optional(CONF_DEFAULT_PRICE, default=0.2001): cv.float_range(min=0),
            cv.Optional(CONF_GRID_CHARGE_MARGIN, default=100): cv.float_range(min=0),
        }
    ).extend(cv.polling_component_schema("10s")),
    _validate,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_charge_output(await cg.get_variable(config[CONF_CHARGE_OUTPUT])))
    cg.add(var.set_discharge_output(await cg.get_variable(config[CONF_DISCHARGE_OUTPUT])))
    cg.add(var.set_soc_sensor(await cg.get_variable(config[CONF_SOC_SENSOR])))
    cg.add(var.set_battery_power_sensor(await cg.get_variable(config[CONF_BATTERY_POWER_SENSOR])))
    cg.add(var.set_pv_power_sensor(await cg.get_variable(config[CONF_PV_POWER_SENSOR])))
    cg.add(var.set_grid_power_sensor(await cg.get_variable(config[CONF_GRID_POWER_SENSOR])))
    if CONF_PV_FORECAST in config:
        cg.add(var.set_pv_forecast(await cg.get_variable(config[CONF_PV_FORECAST])))

    cg.add(var.set_capacity(config[CONF_CAPACITY]))
    cg.add(var.set_max_charge_power(config[CONF_MAX_CHARGE_POWER]))
    cg.add(var.set_max_discharge_power(config[CONF_MAX_DISCHARGE_POWER]))
    cg.add(var.set_soc_min_percent(config[CONF_SOC_MIN]))
    cg.add(var.set_soc_max_percent(config[CONF_SOC_MAX]))
    cg.add(var.set_terminal_value(config[CONF_TERMINAL_VALUE]))
    cg.add(var.set_wear_cost(config[CONF_WEAR_COST]))
    cg.add(var.set_standby_power(config[CONF_STANDBY_POWER]))
    cg.add(var.set_export_price_ratio(config[CONF_EXPORT_PRICE_RATIO]))
    cg.add(var.set_step_seconds(int(config[CONF_STEP].total_seconds)))
    cg.add(var.set_horizon_steps(config[CONF_HORIZON_STEPS]))
    cg.add(var.set_soc_levels(config[CONF_SOC_LEVELS]))
    cg.add(var.set_power_levels(config[CONF_POWER_LEVELS]))
    cg.add(var.set_default_price(config[CONF_DEFAULT_PRICE]))
    cg.add(var.set_grid_charge_margin(config[CONF_GRID_CHARGE_MARGIN]))
