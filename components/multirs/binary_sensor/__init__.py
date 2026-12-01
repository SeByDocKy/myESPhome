import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_BATTERY_CHARGING, DEVICE_CLASS_CONNECTIVITY, DEVICE_CLASS_PROBLEM

from .. import CONF_MULTIRS_ID, MultiRS, multirs_ns

DEPENDENCIES = ["multirs"]

MultiRSBinarySensor = multirs_ns.class_(
    "MultiRSBinarySensor", binary_sensor.BinarySensor, cg.Parented.template(MultiRS)
)

# key -> (BinarySensorKind value, schema). The numeric kinds mirror the C++ enum BinarySensorKind in multirs.h.
BINARY_SENSORS = {
    "charging": (0, dict(device_class=DEVICE_CLASS_BATTERY_CHARGING)),
    "inverting": (1, dict(icon="mdi:sine-wave")),
    "fault": (2, dict(device_class=DEVICE_CLASS_PROBLEM)),
    "ac_in_connected": (3, dict(device_class=DEVICE_CLASS_CONNECTIVITY, icon="mdi:transmission-tower")),
    "remote_control": (4, dict(icon="mdi:remote")),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_MULTIRS_ID): cv.use_id(MultiRS),
        **{
            cv.Optional(key): binary_sensor.binary_sensor_schema(MultiRSBinarySensor, **kwargs)
            for key, (_, kwargs) in BINARY_SENSORS.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_MULTIRS_ID])
    for key, (kind, _) in BINARY_SENSORS.items():
        if key in config:
            var = await binary_sensor.new_binary_sensor(config[key])
            await cg.register_parented(var, config[CONF_MULTIRS_ID])
            cg.add(var.set_kind(kind))
            cg.add(hub.register_binary_sensor(var))
