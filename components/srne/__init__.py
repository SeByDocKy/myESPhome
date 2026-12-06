"""SRNE MPPT solar charge controllers (ML24xx / ML48xx family) over Modbus RTU.

Native ESPHome component: a hub (`srne:`) plus the sensor / text_sensor / binary_sensor / switch / select / button /
number platforms. The hub sits on top of two ESPHome `modbus_controller`s declared in the YAML: a fast one
(`modbus_controller_id`) for the main measurements and a slow one (`slow_modbus_controller_id`) for the registers that
hardly change. The controllers build the read ranges and poll them; the hub only registers the entities with the
right controller and handles the writes.
"""

from __future__ import annotations

import esphome.codegen as cg
from esphome.components.modbus_controller import CONF_MODBUS_CONTROLLER_ID, ModbusController
import esphome.config_validation as cv
from esphome.const import CONF_ID

from .registers import BRIDGE_REGISTERS, is_slow

CODEOWNERS = ["@SeByDocKy"]
AUTO_LOAD = ["modbus_controller"]
DEPENDENCIES = ["modbus_controller"]
MULTI_CONF = True

DOMAIN = "srne"

srne_ns = cg.esphome_ns.namespace("srne")
SrneHub = srne_ns.class_("SrneHub", cg.Component)
SrneValueType = srne_ns.enum("SrneValueType", True)

CONF_SRNE_ID = "srne_id"
# Optional second modbus_controller (same device address, slower update_interval) for the slow-changing registers
CONF_SLOW_MODBUS_CONTROLLER_ID = "slow_modbus_controller_id"

VALUE_TYPES = {
    "U_WORD": SrneValueType.U_WORD,
    "S_WORD": SrneValueType.S_WORD,
    "U_DWORD": SrneValueType.U_DWORD,
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(SrneHub),
        cv.Required(CONF_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
        cv.Optional(CONF_SLOW_MODBUS_CONTROLLER_ID): cv.use_id(ModbusController),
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


# ---------------------------------------------------------------------------
# Helpers shared by the platforms
# ---------------------------------------------------------------------------

# Every platform block may declare `srne_id:` pointing at the hub of the top-level `srne:` block (optional when there
# is a single hub).
SRNE_PLATFORM_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SRNE_ID): cv.use_id(SrneHub),
    }
)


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


def configure_item(var, spec):
    """C++ `SrneItem::configure()` call of an entity that reads a register."""
    cg.add(
        var.configure(
            spec["register"],
            spec["count"],
            VALUE_TYPES[spec["vtype"]],
            spec["mask"],
            spec["sign"],
        )
    )
    if spec["register"] in BRIDGE_REGISTERS:
        cg.add(var.set_bridge(True))


def register_item(hub, var, spec):
    """Register an entity with the fast or the slow controller, according to its register."""
    cg.add(hub.add_item(var, is_slow(spec["register"])))
