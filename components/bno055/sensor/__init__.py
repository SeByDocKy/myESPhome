import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    CONF_TEMPERATURE,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_CELSIUS,
    UNIT_DEGREES,
)
from .. import bno055_ns, BNO055Component, CONF_BNO055_ID

DEPENDENCIES = ["bno055"]

BNO055Sensor = bno055_ns.class_("BNO055Sensor", sensor.Sensor, cg.Parented.template(BNO055Component))
BNO055SensorType = bno055_ns.enum("BNO055SensorType", is_class=True)

CONF_HEADING = "heading"
CONF_ROLL = "roll"
CONF_PITCH = "pitch"

CONF_QUATERNION_W = "quaternion_w"
CONF_QUATERNION_X = "quaternion_x"
CONF_QUATERNION_Y = "quaternion_y"
CONF_QUATERNION_Z = "quaternion_z"

# The per-axis keys (<name>_x / _y / _z) are generated in the loop below:
#   linear_acceleration_*, gravity_*, acceleration_*, gyroscope_*, magnetic_field_*
CONF_LINEAR_ACCELERATION = "linear_acceleration"
CONF_GRAVITY = "gravity"
CONF_ACCELERATION = "acceleration"
CONF_GYROSCOPE = "gyroscope"
CONF_MAGNETIC_FIELD = "magnetic_field"

CONF_CALIBRATION_SYSTEM = "calibration_system"
CONF_CALIBRATION_GYROSCOPE = "calibration_gyroscope"
CONF_CALIBRATION_ACCELEROMETER = "calibration_accelerometer"
CONF_CALIBRATION_MAGNETOMETER = "calibration_magnetometer"

UNIT_METER_PER_SECOND_SQUARED = "m/s²"
UNIT_DEGREE_PER_SECOND = "°/s"
UNIT_MICROTESLA = "µT"

AXES = ("x", "y", "z")


def _schema(unit, accuracy, icon, **kwargs):
    kwargs.setdefault("state_class", STATE_CLASS_MEASUREMENT)
    if unit is not None:
        kwargs["unit_of_measurement"] = unit
    return sensor.sensor_schema(
        BNO055Sensor,
        accuracy_decimals=accuracy,
        icon=icon,
        **kwargs,
    )


# Icon conventions: mdi:axis-<x|y|z>-arrow for linear vectors (acceleration,
# gravity), mdi:axis-<x|y|z>-rotate-clockwise for angular rates, mdi:compass for
# heading, mdi:thermometer for temperature (same as the `ez1m` component).
SENSOR_TYPES = {
    # Euler angles (degrees)
    CONF_HEADING: _schema(UNIT_DEGREES, 2, "mdi:compass"),
    CONF_ROLL: _schema(UNIT_DEGREES, 2, "mdi:rotate-3d"),
    CONF_PITCH: _schema(UNIT_DEGREES, 2, "mdi:angle-acute"),
    # Unit quaternion (dimensionless)
    CONF_QUATERNION_W: _schema(None, 4, "mdi:orbit-variant"),
    CONF_QUATERNION_X: _schema(None, 4, "mdi:orbit-variant"),
    CONF_QUATERNION_Y: _schema(None, 4, "mdi:orbit-variant"),
    CONF_QUATERNION_Z: _schema(None, 4, "mdi:orbit-variant"),
}

for _axis in AXES:
    SENSOR_TYPES[f"{CONF_LINEAR_ACCELERATION}_{_axis}"] = _schema(
        UNIT_METER_PER_SECOND_SQUARED, 3, f"mdi:axis-{_axis}-arrow"
    )
    SENSOR_TYPES[f"{CONF_GRAVITY}_{_axis}"] = _schema(
        UNIT_METER_PER_SECOND_SQUARED, 3, f"mdi:axis-{_axis}-arrow"
    )
    SENSOR_TYPES[f"{CONF_ACCELERATION}_{_axis}"] = _schema(
        UNIT_METER_PER_SECOND_SQUARED, 3, f"mdi:axis-{_axis}-arrow"
    )
    SENSOR_TYPES[f"{CONF_GYROSCOPE}_{_axis}"] = _schema(
        UNIT_DEGREE_PER_SECOND, 2, f"mdi:axis-{_axis}-rotate-clockwise"
    )
    SENSOR_TYPES[f"{CONF_MAGNETIC_FIELD}_{_axis}"] = _schema(UNIT_MICROTESLA, 2, "mdi:magnet")

SENSOR_TYPES[CONF_TEMPERATURE] = _schema(
    UNIT_CELSIUS, 0, "mdi:thermometer", device_class=DEVICE_CLASS_TEMPERATURE
)

# Calibration levels, 0 (uncalibrated) .. 3 (fully calibrated).
for _key in (
    CONF_CALIBRATION_SYSTEM,
    CONF_CALIBRATION_GYROSCOPE,
    CONF_CALIBRATION_ACCELEROMETER,
    CONF_CALIBRATION_MAGNETOMETER,
):
    SENSOR_TYPES[_key] = _schema(
        None, 0, "mdi:check-decagram-outline", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
    )

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BNO055_ID): cv.use_id(BNO055Component),
        **{cv.Optional(key): schema for key, schema in SENSOR_TYPES.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BNO055_ID])
    for key in SENSOR_TYPES:
        if key not in config:
            continue
        conf = config[key]
        sens = await sensor.new_sensor(conf)
        await cg.register_parented(sens, hub)
        cg.add(hub.register_sensor(sens, getattr(BNO055SensorType, key.upper())))
