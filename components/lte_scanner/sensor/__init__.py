import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_SIGNAL_STRENGTH,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_DECIBEL,
    UNIT_HERTZ,
    UNIT_MINUTE,
)

from .. import CONF_CARRIER_ID, CONF_LTE_SCANNER_ID, LteCarrier, LteScanner

DEPENDENCIES = ["lte_scanner"]

TYPES = {
    "tracking_area_code": sensor.sensor_schema(icon="mdi:map-marker-radius", accuracy_decimals=0),
    "enb_id": sensor.sensor_schema(icon="mdi:radio-tower", accuracy_decimals=0),
    "sector_id": sensor.sensor_schema(icon="mdi:angle-acute", accuracy_decimals=0),
    "pci": sensor.sensor_schema(icon="mdi:identifier", accuracy_decimals=0),
    "signal_strength": sensor.sensor_schema(
        unit_of_measurement=UNIT_DECIBEL,
        icon="mdi:signal-cellular-3",
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_SIGNAL_STRENGTH,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "snr": sensor.sensor_schema(
        unit_of_measurement=UNIT_DECIBEL,
        icon="mdi:signal-variant",
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_SIGNAL_STRENGTH,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "last_seen_age": sensor.sensor_schema(
        unit_of_measurement=UNIT_MINUTE,
        icon="mdi:timer-outline",
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_DURATION,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "detection_score": sensor.sensor_schema(
        icon="mdi:signal",
        accuracy_decimals=3,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "frequency_offset": sensor.sensor_schema(
        unit_of_measurement=UNIT_HERTZ,
        icon="mdi:sine-wave",
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_FREQUENCY,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LTE_SCANNER_ID): cv.use_id(LteScanner),
        cv.Required(CONF_CARRIER_ID): cv.use_id(LteCarrier),
        **{cv.Optional(key): schema for key, schema in TYPES.items()},
    }
)


async def to_code(config):
    carrier = await cg.get_variable(config[CONF_CARRIER_ID])
    for key in TYPES:
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(carrier, f"set_{key}_sensor")(sens))
