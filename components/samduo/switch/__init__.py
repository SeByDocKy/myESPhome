import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch

from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA, samduo_ns

DEPENDENCIES = ["samduo"]

SamduoBackupSwitch = samduo_ns.class_("SamduoBackupSwitch", switch.Switch)

SamduoSignSwitch = samduo_ns.class_("SamduoSignSwitch", switch.Switch)

CONF_BACKUP = "backup"
CONF_SAMDUO_SIGN = "samduo_sign"

CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(CONF_BACKUP): switch.switch_schema(
            SamduoBackupSwitch, icon="mdi:power-plug", default_restore_mode="DISABLED"
        ),
        cv.Optional(CONF_SAMDUO_SIGN): switch.switch_schema(
            SamduoSignSwitch,
            icon="mdi:plus-minus-variant",
            entity_category=ENTITY_CATEGORY_CONFIG,
            default_restore_mode="RESTORE_DEFAULT_OFF",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    if CONF_BACKUP in config:
        var = await switch.new_switch(config[CONF_BACKUP])
        await cg.register_parented(var, hub)
        cg.add(hub.set_backup_switch(var))
    if CONF_SAMDUO_SIGN in config:
        var = await switch.new_switch(config[CONF_SAMDUO_SIGN])
        await cg.register_parented(var, hub)
        cg.add(hub.set_samduo_sign_switch(var))
