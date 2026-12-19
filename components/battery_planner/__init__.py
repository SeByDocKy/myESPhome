"""battery_planner: brand-independent battery planner (dynamic programming over a 24 h horizon).

Drives two outputs (charge, discharge) from a SoC, a battery/PV/grid power measurement, a price
vector and a PV forecast (solar_forecast hub). Power sign convention: battery > 0 = charge,
grid > 0 = import.
"""
import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import output, sensor, solar_forecast
from esphome.const import CONF_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["solar_forecast"]
AUTO_LOAD = ["sensor", "text_sensor", "binary_sensor", "output"]

CONF_ID_NAME = "id"  # profile name (a string, not an ESPHome ID)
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
CONF_ETA_CHARGE_MIN = "eta_charge_min"
CONF_ETA_CHARGE_SPAN = "eta_charge_span"
CONF_ETA_DISCHARGE_MIN = "eta_discharge_min"
CONF_ETA_DISCHARGE_SPAN = "eta_discharge_span"
CONF_ETA_EXPONENT = "eta_exponent"
CONF_EXPORT_PRICE_RATIO = "export_price_ratio"
CONF_STEP = "step"
CONF_HORIZON_STEPS = "horizon_steps"
CONF_SOC_LEVELS = "soc_levels"
CONF_POWER_LEVELS = "power_levels"
CONF_DEFAULT_PRICE = "default_price"
CONF_GRID_CHARGE_MARGIN = "grid_charge_margin"
CONF_PRICE_SCHEDULE = "price_schedule"
CONF_PERIODS = "periods"
CONF_FROM = "from"
CONF_TO = "to"
CONF_PRICE = "price"
CONF_TARIFF_DAY_START = "tariff_day_start"

battery_planner_ns = cg.esphome_ns.namespace("battery_planner")
BatteryPlanner = battery_planner_ns.class_("BatteryPlanner", cg.PollingComponent)
SolarForecastSource = solar_forecast.SolarForecastSource


def _validate_step(value):
    value = cv.positive_time_period_seconds(value)
    s = int(value.total_seconds)
    if s < 60 or 86400 % s != 0:
        raise cv.Invalid("step must be at least 1 min and divide 24 h exactly (e.g. 15min, 30min, 1h)")
    return value


_HHMM = re.compile(r"^([01]?\d|2[0-3]):([0-5]\d)$")


def _hhmm(allow_24):
    """'HH:MM' (24 h clock, local time) -> minutes since midnight. '24:00' is accepted for 'to'."""

    def validator(value):
        value = cv.string_strict(value).strip()
        if allow_24 and value == "24:00":
            return 1440
        m = _HHMM.match(value)
        if not m:
            raise cv.Invalid(f"expected a time like '06:00' (24 h clock), got '{value}'")
        return int(m.group(1)) * 60 + int(m.group(2))

    return validator


def _fmt(minutes):
    return f"{minutes // 60:02d}:{minutes % 60:02d}"


def _validate_profile(profile):
    """Every minute of the local day must belong to exactly one period."""
    price = [None] * 1440
    for period in profile[CONF_PERIODS]:
        a, b = period[CONF_FROM], period[CONF_TO]
        if a == b:
            raise cv.Invalid(f"period {_fmt(a)} -> {_fmt(b)} is empty (use '00:00' -> '24:00' for a whole day)")
        minutes = range(a, b) if b > a else list(range(a, 1440)) + list(range(0, b))  # b < a wraps over midnight
        for m in minutes:
            if price[m] is not None:
                raise cv.Invalid(f"profile '{profile[CONF_ID_NAME]}': periods overlap at {_fmt(m)}")
            price[m] = period[CONF_PRICE]
    missing = [m for m in range(1440) if price[m] is None]
    if missing:
        raise cv.Invalid(
            f"profile '{profile[CONF_ID_NAME]}': periods must cover the whole day, nothing is defined at "
            f"{_fmt(missing[0])} ({len(missing)} min missing)"
        )
    # run-length encode into (start, end, price) segments
    segments = []
    start = 0
    for m in range(1, 1441):
        if m == 1440 or price[m] != price[start]:
            segments.append((start, m, price[start]))
            start = m
    profile["_segments"] = segments
    return profile


def _validate_schedule(profiles):
    ids = [p[CONF_ID_NAME] for p in profiles]
    if len(set(ids)) != len(ids):
        raise cv.Invalid("profile ids must be unique")
    if len(ids) > 20:
        raise cv.Invalid("at most 20 price profiles")
    return profiles


def _validate(config):
    if config[CONF_SOC_MIN] + 5 > config[CONF_SOC_MAX]:
        raise cv.Invalid("soc_max must be at least 5 points above soc_min")
    for kind in ("charge", "discharge"):
        lo, span = config[f"eta_{kind}_min"], config[f"eta_{kind}_span"]
        if lo + span > 1.0:
            raise cv.Invalid(f"eta_{kind}_min + eta_{kind}_span must not exceed 1.0 (got {lo + span:.2f})")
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
            cv.Optional(CONF_ETA_CHARGE_MIN, default=0.72): cv.float_range(min=0.3, max=1.0),
            cv.Optional(CONF_ETA_CHARGE_SPAN, default=0.22): cv.float_range(min=0.0, max=0.7),
            cv.Optional(CONF_ETA_DISCHARGE_MIN, default=0.70): cv.float_range(min=0.3, max=1.0),
            cv.Optional(CONF_ETA_DISCHARGE_SPAN, default=0.23): cv.float_range(min=0.0, max=0.7),
            cv.Optional(CONF_ETA_EXPONENT, default=0.35): cv.float_range(min=0.05, max=2.0),
            cv.Optional(CONF_EXPORT_PRICE_RATIO, default=0.0): cv.float_range(min=0, max=1),
            cv.Optional(CONF_STEP, default="15min"): _validate_step,
            cv.Optional(CONF_HORIZON_STEPS, default=96): cv.int_range(min=8, max=288),
            cv.Optional(CONF_SOC_LEVELS, default=61): cv.int_range(min=11, max=201),
            cv.Optional(CONF_POWER_LEVELS, default=9): cv.int_range(min=3, max=25),
            cv.Optional(CONF_DEFAULT_PRICE, default=0.2001): cv.float_range(min=0),
            cv.Optional(CONF_GRID_CHARGE_MARGIN, default=100): cv.float_range(min=0),
            cv.Optional(CONF_TARIFF_DAY_START, default="00:00"): _hhmm(False),
            cv.Optional(CONF_PRICE_SCHEDULE): cv.All(
                cv.requires_component("time"),
                cv.ensure_list(
                    cv.All(
                        cv.Schema(
                            {
                                cv.Required(CONF_ID_NAME): cv.All(cv.string_strict, cv.Length(min=1, max=48)),
                                cv.Required(CONF_PERIODS): cv.All(
                                    cv.ensure_list(
                                        cv.Schema(
                                            {
                                                cv.Required(CONF_FROM): _hhmm(False),
                                                cv.Required(CONF_TO): _hhmm(True),
                                                cv.Required(CONF_PRICE): cv.float_range(min=0),
                                            }
                                        )
                                    ),
                                    cv.Length(min=1),
                                ),
                            }
                        ),
                        _validate_profile,
                    ),
                ),
                cv.Length(min=1),
                _validate_schedule,
            ),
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
    cg.add(var.set_efficiency_charge(config[CONF_ETA_CHARGE_MIN], config[CONF_ETA_CHARGE_SPAN]))
    cg.add(var.set_efficiency_discharge(config[CONF_ETA_DISCHARGE_MIN], config[CONF_ETA_DISCHARGE_SPAN]))
    cg.add(var.set_efficiency_exponent(config[CONF_ETA_EXPONENT]))
    cg.add(var.set_export_price_ratio(config[CONF_EXPORT_PRICE_RATIO]))
    cg.add(var.set_step_seconds(int(config[CONF_STEP].total_seconds)))
    cg.add(var.set_horizon_steps(config[CONF_HORIZON_STEPS]))
    cg.add(var.set_soc_levels(config[CONF_SOC_LEVELS]))
    cg.add(var.set_power_levels(config[CONF_POWER_LEVELS]))
    cg.add(var.set_default_price(config[CONF_DEFAULT_PRICE]))
    cg.add(var.set_grid_charge_margin(config[CONF_GRID_CHARGE_MARGIN]))
    if CONF_PRICE_SCHEDULE in config:
        cg.add(var.set_tariff_day_start(config[CONF_TARIFF_DAY_START]))
        for profile in config[CONF_PRICE_SCHEDULE]:
            triples = [float(x) for seg in profile["_segments"] for x in seg]
            cg.add(var.add_price_profile(profile[CONF_ID_NAME], triples))
