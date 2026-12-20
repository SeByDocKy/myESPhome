import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import select
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_SOLCAST_ID, SolcastComponent, solcast_ns

DEPENDENCIES = ["solcast"]

CONF_ESTIMATE = "estimate"

SolcastEstimateSelect = solcast_ns.class_(
    "SolcastEstimateSelect", select.Select, cg.Component, cg.Parented.template(SolcastComponent)
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_SOLCAST_ID): cv.use_id(SolcastComponent),
        cv.Optional(CONF_ESTIMATE): select.select_schema(
            SolcastEstimateSelect, entity_category=ENTITY_CATEGORY_CONFIG, icon="mdi:weather-partly-cloudy"
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SOLCAST_ID])
    if CONF_ESTIMATE in config:
        s = await select.new_select(config[CONF_ESTIMATE], options=["estimate", "estimate10", "estimate90"])
        await cg.register_component(s, config[CONF_ESTIMATE])
        await cg.register_parented(s, hub)
