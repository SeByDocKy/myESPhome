import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_TEMPO_ID, TempoComponent, tempo_ns

DEPENDENCIES = ["tempo"]

CONF_FOLLOW_TEMPO = "follow_tempo"

TempoFollowSwitch = tempo_ns.class_("TempoFollowSwitch", switch.Switch, cg.Component, cg.Parented.template(TempoComponent))

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_TEMPO_ID): cv.use_id(TempoComponent),
        cv.Optional(CONF_FOLLOW_TEMPO): switch.switch_schema(
            TempoFollowSwitch,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:calendar-sync",
            default_restore_mode="RESTORE_DEFAULT_ON",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_TEMPO_ID])
    if CONF_FOLLOW_TEMPO in config:
        s = await switch.new_switch(config[CONF_FOLLOW_TEMPO])
        await cg.register_component(s, config[CONF_FOLLOW_TEMPO])
        await cg.register_parented(s, hub)
