"""Marstek Venus batteries (A, D, E v1/v2, E v3) over Modbus (RTU / RS485, or Modbus TCP).

Native ESPHome component: a hub (`marstek:`) plus the sensor / binary_sensor / text_sensor / number / switch /
select / button platforms. It sits on top of the ESPHome `modbus` bus and `modbus_controller` (declared in the YAML),
which poll the battery, whatever the transport under the bus: a UART wired to the RS485 port of the battery, or
`tcp_uart` + `modbus_tcp_uart` (real Modbus TCP with the MBAP header). The entities available depend on the `model`
chosen in the hub: the register tables in registers.py (generated from the Home Assistant integration
ViperRNMC/marstek_venus_modbus) list them, and every platform rejects, at validation time, a key that the selected
model does not have.
"""

from __future__ import annotations

import esphome.codegen as cg
from esphome.components import modbus_controller
from esphome.components.modbus_controller import CONF_MODBUS_CONTROLLER_ID
import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome.core import CORE
import esphome.final_validate as fv

from .registers import MODEL_NAMES, REGISTERS

CODEOWNERS = ["@SeByDocKy"]
AUTO_LOAD = ["modbus_controller"]
DEPENDENCIES = ["modbus_controller"]
MULTI_CONF = True

DOMAIN = "marstek"

marstek_ns = cg.esphome_ns.namespace("marstek")
MarstekHub = marstek_ns.class_("MarstekHub", cg.Component)

CONF_MARSTEK_ID = "marstek_id"
CONF_MODEL = "model"
CONF_SLOW_MODBUS_CONTROLLER_ID = "slow_modbus_controller_id"
CONF_AUTO_RS485_CONTROL = "auto_rs485_control"
CONF_MAX_CHARGE_POWER = "max_charge_power"
CONF_MAX_DISCHARGE_POWER = "max_discharge_power"
CONF_POWER_STEP = "power_step"

MODELS = tuple(REGISTERS)  # a, d, e_v12, e_v3

# Platforms that carry model dependent entities
PLATFORMS = ("sensor", "binary_sensor", "text_sensor", "number", "switch", "select", "button")

ModbusController = modbus_controller.ModbusController

def _model_max_power(model):
    """Largest charge / discharge power the model accepts (range of the set_charge_power register)."""
    return int(REGISTERS[model]["number"]["set_charge_power"]["max"])


def _validate_power_limits(config):
    limit = _model_max_power(config[CONF_MODEL])
    for key in (CONF_MAX_CHARGE_POWER, CONF_MAX_DISCHARGE_POWER):
        if key not in config:
            config[key] = limit
        elif config[key] > limit:
            raise cv.Invalid(f"The Marstek {MODEL_NAMES[config[CONF_MODEL]]} accepts at most {limit} W", path=[key])
    return config


HUB_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(MarstekHub),
        # Register map of the battery: a (Venus A), d (Venus D), e_v12 (Venus E v1/v2), e_v3 (Venus E v3)
        cv.Required(CONF_MODEL): cv.one_of(*MODELS, lower=True),
        # The modbus_controller (address of the battery, update_interval, retries...) that polls the battery
        cv.Required(CONF_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
        # Optional second modbus_controller with the same address and a slower update_interval: the slow-changing
        # entities (energy totals, versions, schedules...) are polled by it instead of the main one.
        cv.Optional(CONF_SLOW_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
        # Enable the RS485 control mode (register 42000) automatically before writing a command register
        cv.Optional(CONF_AUTO_RS485_CONTROL, default=False): cv.boolean,
        # Used by the `output` platform only: power (W) of an output at 1.0. Default: the maximum of the model
        cv.Optional(CONF_MAX_CHARGE_POWER): cv.int_range(min=1),
        cv.Optional(CONF_MAX_DISCHARGE_POWER): cv.int_range(min=1),
        # Used by the `output` platform only: the requested power is rounded to a multiple of this (W)
        cv.Optional(CONF_POWER_STEP, default=1): cv.int_range(min=1, max=100),
    }
)

CONFIG_SCHEMA = cv.All(HUB_SCHEMA, _validate_power_limits)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    controller = await cg.get_variable(config[CONF_MODBUS_CONTROLLER_ID])
    cg.add(var.set_controller(controller))
    if CONF_SLOW_MODBUS_CONTROLLER_ID in config:
        slow = await cg.get_variable(config[CONF_SLOW_MODBUS_CONTROLLER_ID])
        cg.add(var.set_slow_controller(slow))

    cg.add(var.set_model(MODEL_NAMES[config[CONF_MODEL]]))
    cg.add(var.set_auto_rs485_control(config[CONF_AUTO_RS485_CONTROL]))
    cg.add(var.set_max_charge_power(config[CONF_MAX_CHARGE_POWER]))
    cg.add(var.set_max_discharge_power(config[CONF_MAX_DISCHARGE_POWER]))
    cg.add(var.set_power_step(config[CONF_POWER_STEP]))


# ---------------------------------------------------------------------------
# Helpers shared by the platforms
# ---------------------------------------------------------------------------

# Every platform block declares `marstek_id:` pointing at the hub declared in the top-level `marstek:` block.
MARSTEK_PLATFORM_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_MARSTEK_ID): cv.use_id(MarstekHub),
    }
)


def is_slow(spec):
    """True for an entity of the slow polling class (polled by the slow controller when there is one)."""
    return spec.get("scan", "high") == "low"


def union_specs(platform):
    """All the keys a platform can carry, over every model, with the schema level attributes."""
    out = {}
    for model in MODELS:
        for key, spec in REGISTERS[model][platform].items():
            if key not in out:
                out[key] = dict(spec)
            elif "precision" in spec:
                out[key]["precision"] = max(out[key].get("precision", 0), spec["precision"])
    return out


def _find_hub_config(hubs, hub_id):
    for conf in hubs or []:
        if conf[CONF_ID].id == hub_id.id:
            return conf
    raise cv.Invalid(f"Marstek hub '{hub_id.id}' not found")


def hub_config(hub_id):
    """Configuration of the hub a platform points to (code generation time)."""
    return _find_hub_config(CORE.config.get(DOMAIN), hub_id)


def final_validate_hub_model(hub_id_config):
    """The `model` of the hub a platform config points to (final validate time, before CORE.config is
    populated: unlike hub_config(), this reads from fv.full_config instead)."""
    full = fv.full_config.get()
    hub = _find_hub_config(full.get(DOMAIN), hub_id_config)
    return hub[CONF_MODEL]


def final_validate_platform(platform):
    """Reject the keys the model of the hub does not have."""
    keys = union_specs(platform)

    def _validate(config):
        model = final_validate_hub_model(config[CONF_MARSTEK_ID])
        available = REGISTERS[model][platform]
        for key in config:
            if key in keys and key not in available:
                others = [MODEL_NAMES[m] for m in MODELS if key in REGISTERS[m][platform]]
                raise cv.Invalid(
                    f"'{key}' is not available on the Marstek {MODEL_NAMES[model]} (model: {model}). "
                    f"It exists on: {', '.join(others)}.",
                    path=[key],
                )
        return config

    return _validate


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
