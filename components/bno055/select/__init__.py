import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import select
from esphome.const import ENTITY_CATEGORY_CONFIG
from .. import bno055_ns, BNO055Component, CONF_BNO055_ID

DEPENDENCIES = ["bno055"]

BNO055MountingSelect = bno055_ns.class_(
    "BNO055MountingSelect", select.Select, cg.Parented.template(BNO055Component)
)

CONF_MOUNTING_ORIENTATION = "mounting_orientation"

# Placements P0..P7 of the datasheet (section 3.4, tables 3-4/3-5), in index order.
# Each entry: (name, (X, Y, Z) output axes as signed source axes of the chip, description).
# Index order MUST match MOUNTING_TABLE in bno055.cpp (P1 = chip default).
PLACEMENTS = [
    ("P0", ("-Y", "+X", "+Z"), "face up, rotated 90 deg CCW from P1"),
    ("P1", ("+X", "+Y", "+Z"), "face up, datasheet default"),
    ("P2", ("-X", "-Y", "+Z"), "face up, rotated 180 deg"),
    ("P3", ("+Y", "-X", "+Z"), "face up, rotated 90 deg CW from P1"),
    ("P4", ("+X", "-Y", "-Z"), "face down, flipped about X"),
    ("P5", ("+Y", "+X", "-Z"), "face down, rotated 90 deg CCW from P4"),
    ("P6", ("-Y", "-X", "-Z"), "face down, rotated 180 deg from P4"),
    ("P7", ("-X", "+Y", "-Z"), "face down, rotated 90 deg CW from P4"),
]
DEFAULT_PLACEMENT = "P1"

# (AXIS_MAP_CONFIG, AXIS_MAP_SIGN) as published in the datasheet / Adafruit driver. Used only to
# check at import time that the axes shown in the labels match the registers in bno055.cpp.
_EXPECTED_REGISTERS = [
    (0x21, 0x04), (0x24, 0x00), (0x24, 0x06), (0x21, 0x02),
    (0x24, 0x03), (0x21, 0x01), (0x21, 0x07), (0x24, 0x05),
]
_SOURCE = {"X": 0b00, "Y": 0b01, "Z": 0b10}


def _registers(axes):
    config = sign = 0
    for i, axis in enumerate(axes):  # i: 0 = X, 1 = Y, 2 = Z output
        config |= _SOURCE[axis[1]] << (2 * i)
        if axis[0] == "-":
            sign |= 1 << (2 - i)  # AXIS_MAP_SIGN: x = bit 2, y = bit 1, z = bit 0
    return config, sign


for _name, _axes, _desc in PLACEMENTS:
    assert _registers(_axes) == _EXPECTED_REGISTERS[int(_name[1])], _name

OPTIONS = [
    f"{name}: X={x}, Y={y}, Z={z} ({desc})" for name, (x, y, z), desc in PLACEMENTS
]
INITIAL_OPTION = next(o for o in OPTIONS if o.startswith(DEFAULT_PLACEMENT + ":"))

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BNO055_ID): cv.use_id(BNO055Component),
        cv.Optional(CONF_MOUNTING_ORIENTATION): select.select_schema(
            BNO055MountingSelect,
            icon="mdi:axis-arrow",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BNO055_ID])
    if CONF_MOUNTING_ORIENTATION in config:
        var = await select.new_select(config[CONF_MOUNTING_ORIENTATION], options=OPTIONS)
        await cg.register_parented(var, hub)
        cg.add(hub.register_mounting_select(var))
