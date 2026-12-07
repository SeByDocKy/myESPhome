import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import select
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_BIOFFSR_ID, BIOFFSRComponent, bioffsr_ns

DEPENDENCIES = ["bioffsr"]

ICON_MULTIPLIER = "mdi:multiplication"

BioffsrSelect = bioffsr_ns.class_("BioffsrSelect", select.Select, cg.Component)
SelectKind = bioffsr_ns.enum("SelectKind", True)

CONF_COEFF_MULTIPLIER = "coeff_multiplier"

# The option text is the multiplier applied to the P, I and D coefficients
COEFF_MULTIPLIER_OPTIONS = ["10", "1", "0.1", "0.01"]
COEFF_MULTIPLIER_DEFAULT_INDEX = 1  # "1"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BIOFFSR_ID): cv.use_id(BIOFFSRComponent),
        cv.Optional(CONF_COEFF_MULTIPLIER): select.select_schema(
            BioffsrSelect,
            icon=ICON_MULTIPLIER,
            entity_category=ENTITY_CATEGORY_CONFIG,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BIOFFSR_ID])
    if conf := config.get(CONF_COEFF_MULTIPLIER):
        var = await select.new_select(conf, options=COEFF_MULTIPLIER_OPTIONS)
        await cg.register_component(var, conf)
        await cg.register_parented(var, hub)
        cg.add(var.set_kind(SelectKind.COEFF_MULTIPLIER))
        cg.add(var.set_initial_index(COEFF_MULTIPLIER_DEFAULT_INDEX))
