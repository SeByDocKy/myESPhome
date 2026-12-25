import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG

from .. import CHANNELS, CONF_JSY1088_ID, JSY1088_PLATFORM_SCHEMA, jsy1088_ns

DEPENDENCIES = ["jsy1088"]

RelaySwitch = jsy1088_ns.class_("Jsy1088RelaySwitch", switch.Switch)
TripSwitch = jsy1088_ns.class_("Jsy1088TripSwitch", switch.Switch)
BuzzerSwitch = jsy1088_ns.class_("Jsy1088BuzzerSwitch", switch.Switch)
AlarmType = jsy1088_ns.enum("AlarmType", True)

CONF_RELAY = "relay"
CONF_BUZZER = "buzzer"
TRIPS = {
    "trip_on_voltage_alarm": AlarmType.VOLTAGE,
    "trip_on_current_alarm": AlarmType.CURRENT,
    "trip_on_temperature_alarm": AlarmType.TEMPERATURE,
}


def _schema(cls, icon, **kwargs):
    # The state always comes from the meter: nothing to restore at boot
    return switch.switch_schema(cls, icon=icon, default_restore_mode="DISABLED", **kwargs)


CONFIG_SCHEMA = JSY1088_PLATFORM_SCHEMA.extend(
    {
        **{cv.Optional(f"{CONF_RELAY}{ch}"): _schema(RelaySwitch, "mdi:electric-switch") for ch in CHANNELS},
        **{
            cv.Optional(f"{key}{ch}"): _schema(TripSwitch, "mdi:shield-alert", entity_category=ENTITY_CATEGORY_CONFIG)
            for ch in CHANNELS
            for key in TRIPS
        },
        cv.Optional(CONF_BUZZER): _schema(BuzzerSwitch, "mdi:volume-high", entity_category=ENTITY_CATEGORY_CONFIG),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_JSY1088_ID])
    for ch in CHANNELS:
        if conf := config.get(f"{CONF_RELAY}{ch}"):
            var = await switch.new_switch(conf)
            await cg.register_parented(var, hub)
            cg.add(var.set_channel(ch - 1))
            cg.add(hub.set_relay_switch(ch - 1, var))
        for key, kind in TRIPS.items():
            if conf := config.get(f"{key}{ch}"):
                var = await switch.new_switch(conf)
                await cg.register_parented(var, hub)
                cg.add(var.set_target(ch - 1, kind))
                cg.add(hub.set_trip_switch(ch - 1, kind, var))
                cg.add(hub.require_settings())
    if conf := config.get(CONF_BUZZER):
        var = await switch.new_switch(conf)
        await cg.register_parented(var, hub)
        cg.add(hub.set_buzzer_switch(var))
        cg.add(hub.require_settings())
