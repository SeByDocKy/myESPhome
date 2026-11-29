import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_REACTIVE_POWER,
    DEVICE_CLASS_SIGNAL_STRENGTH,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_DECIBEL_MILLIWATT,
    UNIT_HERTZ,
    UNIT_KILOWATT_HOURS,
    UNIT_PERCENT,
    UNIT_VOLT,
    UNIT_VOLT_AMPS_REACTIVE,
    UNIT_WATT,
)

from .. import CONF_HIBATTERY_ID, HiBatteryHub, hibattery_ns

DEPENDENCIES = ["hibattery"]

SensorKind = hibattery_ns.enum("SensorKind", True)
MAX_INDEX = 4


def _measure(unit, device_class, decimals, icon, **extra):
    return dict(
        unit_of_measurement=unit,
        device_class=device_class,
        state_class=STATE_CLASS_MEASUREMENT,
        accuracy_decimals=decimals,
        icon=icon,
        **extra,
    )


def _power(icon="mdi:flash"):
    return _measure(UNIT_WATT, DEVICE_CLASS_POWER, 1, icon)


def _energy(icon="mdi:lightning-bolt"):
    # Wh on the wire, published in kWh
    return dict(
        unit_of_measurement=UNIT_KILOWATT_HOURS,
        device_class=DEVICE_CLASS_ENERGY,
        state_class=STATE_CLASS_TOTAL_INCREASING,
        accuracy_decimals=3,
        icon=icon,
    )


def _soc(icon="mdi:battery-50"):
    return _measure(UNIT_PERCENT, DEVICE_CLASS_BATTERY, 1, icon)


def _temperature():
    return _measure(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE, 1, "mdi:thermometer")


def _port(prefix, icon, frequency):
    """Fields of one entry of `grid` in device/state: yaml name -> (SensorKind member, schema attributes)."""
    fields = {
        "voltage": (f"{prefix}_VOLTAGE", _measure(UNIT_VOLT, DEVICE_CLASS_VOLTAGE, 1, "mdi:sine-wave")),
        "current": (f"{prefix}_CURRENT", _measure(UNIT_AMPERE, DEVICE_CLASS_CURRENT, 2, "mdi:current-ac")),
        "power": (f"{prefix}_POWER", _power(icon)),
        "reactive_power": (
            f"{prefix}_REACTIVE_POWER",
            _measure(UNIT_VOLT_AMPS_REACTIVE, DEVICE_CLASS_REACTIVE_POWER, 1, "mdi:flash-triangle"),
        ),
        "energy_in_today": (f"{prefix}_ENERGY_IN_TODAY", _energy(icon)),
        "energy_out_today": (f"{prefix}_ENERGY_OUT_TODAY", _energy(icon)),
        "energy_in_total": (f"{prefix}_ENERGY_IN_TOTAL", _energy(icon)),
        "energy_out_total": (f"{prefix}_ENERGY_OUT_TOTAL", _energy(icon)),
    }
    if frequency:
        fields["frequency"] = (
            f"{prefix}_FREQUENCY",
            _measure(UNIT_HERTZ, DEVICE_CLASS_FREQUENCY, 2, "mdi:sine-wave"),
        )
    return fields


# group -> {yaml name: (SensorKind member, schema attributes)}
GROUPS = {
    "dc_channels": {
        "power": ("PV_POWER", _power("mdi:solar-power")),
        "energy_today": ("PV_ENERGY_TODAY", _energy("mdi:solar-power")),
    },
    "battery": {
        "soc": ("BATTERY_SOC", _soc()),
        "power": ("BATTERY_POWER", _power("mdi:battery-charging")),
        "voltage": ("BATTERY_VOLTAGE", _measure(UNIT_VOLT, DEVICE_CLASS_VOLTAGE, 2, "mdi:sine-wave")),
        "current": ("BATTERY_CURRENT", _measure(UNIT_AMPERE, DEVICE_CLASS_CURRENT, 2, "mdi:current-dc")),
        "dc_power": ("BATTERY_DC_POWER", _power("mdi:current-dc")),
        "temperature": ("BATTERY_TEMPERATURE", _temperature()),
        "pack_count": (
            "BATTERY_PACK_COUNT",
            dict(accuracy_decimals=0, icon="mdi:battery-plus-variant", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
        ),
    },
    "grid": _port("GRID", "mdi:transmission-tower", True),
    "eps": _port("EPS", "mdi:power-socket-eu", True),
    "inverter": _port("INVERTER", "mdi:current-ac", False),
    "system": {
        "soc": ("SYSTEM_SOC", _soc("mdi:battery-70")),
        "pv_power": ("SYSTEM_PV_POWER", _power("mdi:solar-power")),
        "pv2_power": ("SYSTEM_PV2_POWER", _power("mdi:solar-power-variant")),
        "plug_power": ("SYSTEM_PLUG_POWER", _power("mdi:power-plug")),
        "battery_power": ("SYSTEM_BATTERY_POWER", _power("mdi:battery-charging")),
        "grid_power": ("SYSTEM_GRID_POWER", _power("mdi:transmission-tower")),
        "load_power": ("SYSTEM_LOAD_POWER", _power("mdi:home-lightning-bolt")),
        "smart_plug_power": ("SYSTEM_SMART_PLUG_POWER", _power("mdi:power-socket-eu")),
        "eps_power": ("SYSTEM_EPS_POWER", _power("mdi:power-socket-eu")),
        "pv2_energy_today": ("SYSTEM_PV2_ENERGY_TODAY", _energy("mdi:solar-power-variant")),
        "charge_energy_today": ("SYSTEM_CHARGE_ENERGY_TODAY", _energy("mdi:battery-plus")),
        "discharge_energy_today": ("SYSTEM_DISCHARGE_ENERGY_TODAY", _energy("mdi:battery-minus")),
        "plug_output_energy_today": ("SYSTEM_PLUG_OUTPUT_ENERGY_TODAY", _energy("mdi:power-plug")),
        "plug_input_energy_today": ("SYSTEM_PLUG_INPUT_ENERGY_TODAY", _energy("mdi:power-plug-battery")),
        "eps_input_energy_today": ("SYSTEM_EPS_INPUT_ENERGY_TODAY", _energy("mdi:power-socket-eu")),
        "eps_output_energy_today": ("SYSTEM_EPS_OUTPUT_ENERGY_TODAY", _energy("mdi:power-socket-eu")),
    },
}
FLAT = {
    "rssi": (
        "RSSI",
        _measure(
            UNIT_DECIBEL_MILLIWATT,
            DEVICE_CLASS_SIGNAL_STRENGTH,
            0,
            "mdi:wifi",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    ),
}
PV_CHANNEL = {"power": ("PV_CHANNEL_POWER", _power("mdi:solar-panel"))}
PACK = {"soc": ("PACK_SOC", _soc()), "temperature": ("PACK_TEMPERATURE", _temperature())}


def _fields_schema(fields):
    return cv.Schema({cv.Optional(name): sensor.sensor_schema(**attrs) for name, (_k, attrs) in fields.items()})


def _indexed(prefix, fields):
    return {cv.Optional(f"{prefix}{i}"): _fields_schema(fields) for i in range(MAX_INDEX)}


def _group_schema(group):
    schema = _fields_schema(GROUPS[group])
    if group == "dc_channels":
        schema = schema.extend(_indexed("pv", PV_CHANNEL))
    if group == "battery":
        schema = schema.extend({cv.Optional("packs"): cv.Schema(_indexed("pack", PACK))})
    return schema


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_HIBATTERY_ID): cv.use_id(HiBatteryHub),
        **{cv.Optional(name): sensor.sensor_schema(**attrs) for name, (_k, attrs) in FLAT.items()},
        **{cv.Optional(group): _group_schema(group) for group in GROUPS},
    }
)


def _entities(config):
    """Yield (SensorKind member, index, entity config) for every configured sensor."""

    def pick(conf, fields, index=0):
        for name, (kind, _attrs) in fields.items():
            if name in conf:
                yield kind, index, conf[name]

    yield from pick(config, FLAT)
    for group, fields in GROUPS.items():
        yield from pick(config.get(group, {}), fields)
    dc = config.get("dc_channels", {})
    packs = config.get("battery", {}).get("packs", {})
    for i in range(MAX_INDEX):
        yield from pick(dc.get(f"pv{i}", {}), PV_CHANNEL, i)
        yield from pick(packs.get(f"pack{i}", {}), PACK, i)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_HIBATTERY_ID])
    for kind, index, conf in _entities(config):
        var = await sensor.new_sensor(conf)
        cg.add(hub.add_sensor(getattr(SensorKind, kind), index, var))
