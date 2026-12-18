"""tempo: EDF Tempo colour of today and tomorrow (api-couleur-tempo.fr), optionally driving the price profiles of battery_planner."""
import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.const import CONF_ID, CONF_URL

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["http_request", "time"]
AUTO_LOAD = ["json", "text_sensor"]

CONF_TEMPO_ID = "tempo_id"
CONF_PLANNER = "planner"
CONF_PROFILES = "profiles"
CONF_BLUE = "blue"
CONF_WHITE = "white"
CONF_RED = "red"

DEFAULT_URL = "https://www.api-couleur-tempo.fr/api/jourTempo"

tempo_ns = cg.esphome_ns.namespace("tempo")
TempoComponent = tempo_ns.class_("TempoComponent", cg.PollingComponent)
Color = tempo_ns.enum("Color", is_class=True)
# Same C++ class as in the battery_planner component; declared here so that this component can be loaded
# without importing the other one (the ID is matched by its type name).
BatteryPlanner = cg.esphome_ns.namespace("battery_planner").class_("BatteryPlanner", cg.PollingComponent)


def _validate(config):
    if (CONF_PLANNER in config) != (CONF_PROFILES in config):
        raise cv.Invalid("'planner' and 'profiles' must be given together")
    return config


def _final_validate(config):
    if CONF_PLANNER not in config:
        return config
    full = fv.full_config.get()
    hub = full.get("battery_planner")
    if isinstance(hub, list):
        hub = hub[0] if hub else None
    ids = [p["id"] for p in (hub or {}).get("price_schedule", [])]
    if not ids:
        raise cv.Invalid("the battery_planner hub has no price_schedule: define the Tempo profiles there")
    for colour in (CONF_BLUE, CONF_WHITE, CONF_RED):
        wanted = config[CONF_PROFILES][colour]
        if wanted not in ids:
            raise cv.Invalid(f"profiles.{colour}: '{wanted}' is not a profile of price_schedule (available: {', '.join(ids)})")
    return config


FINAL_VALIDATE_SCHEMA = _final_validate

CONFIG_SCHEMA = cv.All(
    cv.only_with_framework("esp-idf"),
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(TempoComponent),
            cv.Optional(CONF_PLANNER): cv.use_id(BatteryPlanner),
            cv.Optional(CONF_PROFILES): cv.Schema(
                {
                    cv.Required(CONF_BLUE): cv.string_strict,
                    cv.Required(CONF_WHITE): cv.string_strict,
                    cv.Required(CONF_RED): cv.string_strict,
                }
            ),
            cv.Optional(CONF_URL, default=DEFAULT_URL): cv.url,
        }
    ).extend(cv.polling_component_schema("30min")),
    _validate,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_base_url(config[CONF_URL].rstrip("/")))
    if CONF_PLANNER in config:
        cg.add_define("USE_TEMPO_PLANNER")
        cg.add(var.set_planner(await cg.get_variable(config[CONF_PLANNER])))
        for key, colour in ((CONF_BLUE, "BLUE"), (CONF_WHITE, "WHITE"), (CONF_RED, "RED")):
            cg.add(var.set_profile(getattr(Color, colour), config[CONF_PROFILES][key]))
