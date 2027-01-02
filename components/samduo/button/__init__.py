import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import button

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA, samduo_ns

DEPENDENCIES = ["samduo"]

SamduoReleaseButton = samduo_ns.class_("SamduoReleaseButton", button.Button)

CONF_RELEASE_CONTROL = "release_control"

CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {cv.Optional(CONF_RELEASE_CONTROL): button.button_schema(SamduoReleaseButton, icon="mdi:lock-open-variant")}
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    if CONF_RELEASE_CONTROL in config:
        var = await button.new_button(config[CONF_RELEASE_CONTROL])
        await cg.register_parented(var, hub)
