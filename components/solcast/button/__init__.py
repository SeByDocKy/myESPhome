import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import button

from .. import CONF_SOLCAST_ID, SolcastComponent, solcast_ns

DEPENDENCIES = ["solcast"]

CONF_UPDATE_NOW = "update_now"

SolcastUpdateButton = solcast_ns.class_("SolcastUpdateButton", button.Button, cg.Parented.template(SolcastComponent))

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SOLCAST_ID): cv.use_id(SolcastComponent),
        cv.Optional(CONF_UPDATE_NOW): button.button_schema(
            SolcastUpdateButton,
            icon="mdi:cloud-refresh",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SOLCAST_ID])
    if CONF_UPDATE_NOW in config:
        b = await button.new_button(config[CONF_UPDATE_NOW])
        await cg.register_parented(b, hub)
