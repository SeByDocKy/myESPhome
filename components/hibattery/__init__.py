"""Native ESPHome component for the Hoymiles HiBattery (4020 X) over its local MQTT protocol.

The battery is an MQTT *client*: the S-Miles Home app ("MQTT Service") lets you point it at your own broker.
The `mqtt_broker` component runs that broker on the ESP32 and this hub decodes / drives the battery:

    HiBattery  <--MQTT-->  mqtt_broker on the ESP32  <--native API-->  Home Assistant

Sign convention of this component (opposite to the Hoymiles wire protocol):
battery power and power setpoint are POSITIVE when charging and NEGATIVE when discharging.
"""

from esphome import automation
import esphome.codegen as cg
from esphome.components.mqtt_broker import CONF_MQTT_BROKER_ID, MqttBrokerComponent
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_MODE, CONF_POWER
import esphome.final_validate as fv

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["network", "mqtt_broker"]
AUTO_LOAD = ["json"]
MULTI_CONF = True

hibattery_ns = cg.esphome_ns.namespace("hibattery")
HiBatteryHub = hibattery_ns.class_("HiBatteryHub", cg.Component)
TouSlot = hibattery_ns.struct("TouSlot")
SendTouDayPlanAction = hibattery_ns.class_("SendTouDayPlanAction", automation.Action)
SendTouWeekPlanAction = hibattery_ns.class_("SendTouWeekPlanAction", automation.Action)

CONF_HIBATTERY_ID = "hibattery_id"
CONF_DEVICE_ID = "device_id"
CONF_TOPIC_PREFIX = "topic_prefix"
CONF_SETPOINT_REFRESH = "setpoint_refresh"
CONF_OFFLINE_TIMEOUT = "offline_timeout"
CONF_MAX_POWER = "max_power"
CONF_TOU_PLANS = "tou_plans"
CONF_SLOTS = "slots"
CONF_NAME = "name"
CONF_START = "start"
CONF_END = "end"
CONF_SOC = "soc"
CONF_DAY_INDEX = "day_index"
CONF_PLAN = "plan"
CONF_PAYLOAD = "payload"

MAX_SLOTS = 12
# Wire values of the TOU slot modes
TOU_MODES = {"forced_charge": 1, "pv_charge": 2, "self_consumption": 4}


def _device_id(value):
    value = cv.string_strict(value)
    if not value or any(c in value for c in "#+/\0 "):
        raise cv.Invalid("must be the device identifier used in the MQTT topics (e.g. MSA-280000000000)")
    return value


def _topic_prefix(value):
    value = cv.string_strict(value)
    if not value or any(c in value for c in "#+\0") or value.startswith("/") or value.endswith("/"):
        raise cv.Invalid("must be a non-empty MQTT topic prefix without '#', '+' or a leading / trailing '/'")
    return value


def _quarter(value):
    """'HH:MM' on a 15 minute grid ('24:00' allowed) -> quarter of hour index 0..96."""
    value = cv.string_strict(value)
    try:
        hours, minutes = (int(x) for x in value.split(":"))
    except ValueError as err:
        raise cv.Invalid("time must be written \"HH:MM\"") from err
    if not (0 <= hours <= 24 and minutes in (0, 15, 30, 45)) or (hours == 24 and minutes):
        raise cv.Invalid("time must be between 00:00 and 24:00, in 15 minute steps")
    return hours * 4 + minutes // 15


SLOT_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_START): _quarter,
        cv.Required(CONF_END): _quarter,
        cv.Required(CONF_MODE): cv.enum(TOU_MODES, lower=True),
        # forced_charge / pv_charge: stop charging at this SOC. self_consumption: stop discharging at this SOC.
        cv.Optional(CONF_SOC): cv.int_range(min=10, max=100),
        # forced_charge: charge power limit. self_consumption: discharge power limit. Unused by pv_charge.
        cv.Optional(CONF_POWER, default=800): cv.int_range(min=100, max=20000),
    }
)


def _slots(value):
    slots = cv.All(cv.ensure_list(SLOT_SCHEMA), cv.Length(min=1, max=MAX_SLOTS))(value)
    previous_end = 0
    for slot in slots:
        if slot[CONF_START] >= slot[CONF_END]:
            raise cv.Invalid("every slot must end after it starts (split a slot that crosses midnight)")
        if slot[CONF_START] < previous_end:
            raise cv.Invalid("slots must be listed in chronological order without overlap")
        previous_end = slot[CONF_END]
    return slots


PLAN_SCHEMA = cv.Schema({cv.Required(CONF_NAME): cv.string_strict, cv.Required(CONF_SLOTS): _slots})


def _validate_plans(config):
    names = [p[CONF_NAME] for p in config.get(CONF_TOU_PLANS, [])]
    if len(names) != len(set(names)):
        raise cv.Invalid("TOU plan names must be unique", path=[CONF_TOU_PLANS])
    for plan in config.get(CONF_TOU_PLANS, []):
        for slot in plan[CONF_SLOTS]:
            if slot[CONF_POWER] > config[CONF_MAX_POWER]:
                raise cv.Invalid(
                    f"plan '{plan[CONF_NAME]}': power {slot[CONF_POWER]} W exceeds max_power", path=[CONF_TOU_PLANS]
                )
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HiBatteryHub),
            cv.GenerateID(CONF_MQTT_BROKER_ID): cv.use_id(MqttBrokerComponent),
            cv.Required(CONF_DEVICE_ID): _device_id,
            cv.Optional(CONF_TOPIC_PREFIX, default="homeassistant"): _topic_prefix,
            # The battery drops an MQTT setpoint that is not repeated at least once a minute
            cv.Optional(CONF_SETPOINT_REFRESH, default="10s"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(seconds=1), max=cv.TimePeriod(seconds=50)),
            ),
            cv.Optional(CONF_OFFLINE_TIMEOUT, default="30s"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(seconds=5), max=cv.TimePeriod(hours=1)),
            ),
            # Upper bound of the power settings (both directions); the battery may narrow it
            cv.Optional(CONF_MAX_POWER, default=2500): cv.int_range(min=100, max=20000),
            cv.Optional(CONF_TOU_PLANS): cv.All(cv.ensure_list(PLAN_SCHEMA), cv.Length(max=16)),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _validate_plans,
    cv.only_on_esp32,
)


def _final_validate(config):
    for hub in fv.full_config.get().get("hibattery") or []:
        if hub[CONF_ID].id != config[CONF_ID].id and hub[CONF_DEVICE_ID] == config[CONF_DEVICE_ID]:
            raise cv.Invalid(f"device_id '{config[CONF_DEVICE_ID]}' is used by several hibattery hubs")
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    broker = await cg.get_variable(config[CONF_MQTT_BROKER_ID])
    cg.add(var.set_mqtt_broker(broker))
    cg.add(var.set_device_id(config[CONF_DEVICE_ID]))
    cg.add(var.set_topic_prefix(config[CONF_TOPIC_PREFIX]))
    cg.add(var.set_setpoint_refresh(config[CONF_SETPOINT_REFRESH]))
    cg.add(var.set_offline_timeout(config[CONF_OFFLINE_TIMEOUT]))
    cg.add(var.set_max_power(config[CONF_MAX_POWER]))
    for plan_index, plan in enumerate(config.get(CONF_TOU_PLANS, [])):
        cg.add(var.add_tou_plan(plan[CONF_NAME]))
        for slot in plan[CONF_SLOTS]:
            mode = TOU_MODES[slot[CONF_MODE]]
            soc = slot.get(CONF_SOC, 10 if mode == 4 else 100)
            cg.add(
                var.add_tou_slot(plan_index, mode, slot[CONF_START], slot[CONF_END], soc, slot[CONF_POWER])
            )


@automation.register_action(
    "hibattery.send_tou_day_plan",
    SendTouDayPlanAction,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(HiBatteryHub),
            cv.Optional(CONF_DAY_INDEX, default=1): cv.templatable(cv.int_range(min=1, max=8)),
            # JSON array of slots, as in the Hoymiles protocol (mode, ts, te, sh, sl, pc, pd)
            cv.Required(CONF_PAYLOAD): cv.templatable(cv.string),
        }
    ),
    synchronous=True,
)
async def send_tou_day_plan_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    cg.add(var.set_day_index(await cg.templatable(config[CONF_DAY_INDEX], args, cg.int_)))
    cg.add(var.set_payload(await cg.templatable(config[CONF_PAYLOAD], args, cg.std_string)))
    return var


@automation.register_action(
    "hibattery.send_tou_week_plan",
    SendTouWeekPlanAction,
    cv.Schema(
        {
            cv.GenerateID(): cv.use_id(HiBatteryHub),
            # JSON array: [{"week": ["Mon", ...], "day_idx": 1}, ...]
            cv.Required(CONF_PAYLOAD): cv.templatable(cv.string),
        }
    ),
    synchronous=True,
)
async def send_tou_week_plan_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    cg.add(var.set_payload(await cg.templatable(config[CONF_PAYLOAD], args, cg.std_string)))
    return var
