import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv

from .. import CONF_CARRIER_ID, CONF_LTE_SCANNER_ID, LteCarrier, LteScanner

DEPENDENCIES = ["lte_scanner"]

CONF_OPERATOR = "operator"
CONF_CELL_IDENTITY = "cell_identity"
CONF_CELLS = "cells"

CARRIER_TYPES = {
    CONF_OPERATOR: text_sensor.text_sensor_schema(icon="mdi:sim"),
    CONF_CELL_IDENTITY: text_sensor.text_sensor_schema(icon="mdi:radio-tower"),
}


def _needs_carrier(config):
    if any(key in config for key in CARRIER_TYPES) and CONF_CARRIER_ID not in config:
        raise cv.Invalid(f"'{CONF_CARRIER_ID}' is required for {', '.join(CARRIER_TYPES)}")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(CONF_LTE_SCANNER_ID): cv.use_id(LteScanner),
            cv.Optional(CONF_CARRIER_ID): cv.use_id(LteCarrier),
            cv.Optional(CONF_CELLS): text_sensor.text_sensor_schema(icon="mdi:format-list-bulleted"),
            **{cv.Optional(key): schema for key, schema in CARRIER_TYPES.items()},
        }
    ),
    _needs_carrier,
)


async def to_code(config):
    if CONF_CELLS in config:
        parent = await cg.get_variable(config[CONF_LTE_SCANNER_ID])
        sens = await text_sensor.new_text_sensor(config[CONF_CELLS])
        cg.add(parent.set_cells_text_sensor(sens))
    for key in CARRIER_TYPES:
        if key in config:
            carrier = await cg.get_variable(config[CONF_CARRIER_ID])
            sens = await text_sensor.new_text_sensor(config[key])
            cg.add(getattr(carrier, f"set_{key}_text_sensor")(sens))
