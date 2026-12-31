import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import button
from esphome.const import ENTITY_CATEGORY_CONFIG
from .. import bno055_ns, BNO055Component, CONF_BNO055_ID

DEPENDENCIES = ["bno055"]

BNO055SaveCalibrationButton = bno055_ns.class_(
    "BNO055SaveCalibrationButton", button.Button, cg.Parented.template(BNO055Component)
)
BNO055ResetCalibrationButton = bno055_ns.class_(
    "BNO055ResetCalibrationButton", button.Button, cg.Parented.template(BNO055Component)
)

CONF_SAVE_CALIBRATION_NOW = "save_calibration_now"
CONF_RESET_CALIBRATION = "reset_calibration"

# Icon conventions: mdi:restart for a reset (same as the `tsungen3` reset button).
BUTTON_TYPES = {
    CONF_SAVE_CALIBRATION_NOW: button.button_schema(
        BNO055SaveCalibrationButton,
        icon="mdi:content-save",
        entity_category=ENTITY_CATEGORY_CONFIG,
    ),
    CONF_RESET_CALIBRATION: button.button_schema(
        BNO055ResetCalibrationButton,
        icon="mdi:restart",
        entity_category=ENTITY_CATEGORY_CONFIG,
    ),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BNO055_ID): cv.use_id(BNO055Component),
        **{cv.Optional(key): schema for key, schema in BUTTON_TYPES.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BNO055_ID])
    for key in BUTTON_TYPES:
        if key not in config:
            continue
        var = await button.new_button(config[key])
        await cg.register_parented(var, hub)
