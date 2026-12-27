import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv

from .. import CONF_CARRIER_ID, CONF_LTE_SCANNER_ID, LteCarrier, LteScanner

DEPENDENCIES = ["lte_scanner"]

CONF_DETECTED = "detected"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LTE_SCANNER_ID): cv.use_id(LteScanner),
        cv.Required(CONF_CARRIER_ID): cv.use_id(LteCarrier),
        cv.Optional(CONF_DETECTED): binary_sensor.binary_sensor_schema(icon="mdi:radio-tower"),
    }
)


async def to_code(config):
    carrier = await cg.get_variable(config[CONF_CARRIER_ID])
    if conf := config.get(CONF_DETECTED):
        sens = await binary_sensor.new_binary_sensor(conf)
        cg.add(carrier.set_detected_binary_sensor(sens))
