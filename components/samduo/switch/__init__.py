import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch

from .. import CONF_SAMDUO_ID, SAMDUO_PLATFORM_SCHEMA, samduo_ns

DEPENDENCIES = ["samduo"]

SamduoBackupSwitch = samduo_ns.class_("SamduoBackupSwitch", switch.Switch)

CONF_BACKUP = "backup"

CONFIG_SCHEMA = SAMDUO_PLATFORM_SCHEMA.extend(
    {
        cv.Optional(CONF_BACKUP): switch.switch_schema(
            SamduoBackupSwitch, icon="mdi:power-plug", default_restore_mode="DISABLED"
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_SAMDUO_ID])
    if CONF_BACKUP in config:
        var = await switch.new_switch(config[CONF_BACKUP])
        await cg.register_parented(var, hub)
        cg.add(hub.set_backup_switch(var))
