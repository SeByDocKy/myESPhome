import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_CONNECTIVITY, DEVICE_CLASS_HEAT, ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_HIBATTERY_ID, HiBatteryHub, hibattery_ns

DEPENDENCIES = ["hibattery"]

BinaryKind = hibattery_ns.enum("BinaryKind", True)

# config key -> (BinaryKind member, schema attributes)
BINARY_SENSORS = {
    "online": ("ONLINE", dict(device_class=DEVICE_CLASS_CONNECTIVITY, entity_category=ENTITY_CATEGORY_DIAGNOSTIC)),
    "client_connected": (
        "CLIENT_CONNECTED",
        dict(device_class=DEVICE_CLASS_CONNECTIVITY, entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:lan-connect"),
    ),
    "heating": ("HEATING", dict(device_class=DEVICE_CLASS_HEAT, icon="mdi:radiator")),
    "system_heating": ("SYSTEM_HEATING", dict(device_class=DEVICE_CLASS_HEAT, icon="mdi:radiator")),
    "power_control_active": ("POWER_CONTROL_ACTIVE", dict(icon="mdi:remote")),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_HIBATTERY_ID): cv.use_id(HiBatteryHub),
        **{
            cv.Optional(key): binary_sensor.binary_sensor_schema(**attrs)
            for key, (_kind, attrs) in BINARY_SENSORS.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_HIBATTERY_ID])
    for key, (kind, _attrs) in BINARY_SENSORS.items():
        if key in config:
            var = await binary_sensor.new_binary_sensor(config[key])
            cg.add(hub.add_binary_sensor(getattr(BinaryKind, kind), var))
