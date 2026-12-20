"""Solcast PV forecast provider for the solar_forecast hub (hobbyist or commercial rooftop sites)."""
import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import solar_forecast
from esphome.const import CONF_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["http_request"]
AUTO_LOAD = ["json", "solar_forecast"]

CONF_SOLCAST_ID = "solcast_id"
CONF_API_KEY = "api_key"
CONF_SITES = "sites"
CONF_PLANE = "plane"
CONF_RESOURCE_ID = "resource_id"
CONF_API_LIMIT = "api_limit"
CONF_RESERVED_CALLS = "reserved_calls"
CONF_FIRST_UPDATE_HOUR = "first_update_hour"
CONF_LAST_UPDATE_HOUR = "last_update_hour"
CONF_ESTIMATE = "estimate"
CONF_FORECAST_HOURS = "forecast_hours"

solcast_ns = cg.esphome_ns.namespace("solcast")
SolcastComponent = solcast_ns.class_("SolcastComponent", cg.Component, solar_forecast.SolarProvider)

_RESOURCE_ID_RE = re.compile(r"^[A-Za-z0-9-]{4,64}$")
_API_KEY_RE = re.compile(r"^[A-Za-z0-9._~+/=-]{8,}$")


def _resource_id(value):
    value = cv.string_strict(value)
    if not _RESOURCE_ID_RE.match(value):
        raise cv.Invalid("resource_id may only contain letters, digits and '-' (e.g. xxxx-xxxx-xxxx-xxxx)")
    return value


def _api_key(value):
    value = cv.string_strict(value)
    if not _API_KEY_RE.match(value):
        raise cv.Invalid("invalid Solcast API key (at least 8 characters, no spaces)")
    return value


SITE_SCHEMA = cv.Schema(
    {
        # Name of the plane of the solar_forecast hub that this Solcast rooftop site feeds
        cv.Required(CONF_PLANE): cv.string_strict,
        # "xxxx-xxxx-xxxx-xxxx" shown in the site details of the Solcast toolkit
        cv.Required(CONF_RESOURCE_ID): _resource_id,
    }
)


def _validate(config):
    sites = config[CONF_SITES]
    planes = [s[CONF_PLANE] for s in sites]
    if len(set(planes)) != len(planes):
        raise cv.Invalid("each plane can have only one Solcast site")
    ids = [s[CONF_RESOURCE_ID].lower() for s in sites]
    if len(set(ids)) != len(ids):
        raise cv.Invalid("the same Solcast site is listed twice")
    if config[CONF_FIRST_UPDATE_HOUR] >= config[CONF_LAST_UPDATE_HOUR]:
        raise cv.Invalid("first_update_hour must be earlier than last_update_hour")
    usable = config[CONF_API_LIMIT] - config[CONF_RESERVED_CALLS]
    if usable < len(sites):
        raise cv.Invalid(
            f"api_limit - reserved_calls ({usable}) is smaller than the number of sites ({len(sites)}): "
            "not even one complete update fits in the daily quota"
        )
    return config


CONFIG_SCHEMA = cv.All(
    cv.only_with_framework("esp-idf"),
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(SolcastComponent),
            cv.Required(CONF_API_KEY): _api_key,
            cv.Required(CONF_SITES): cv.All(cv.ensure_list(SITE_SCHEMA), cv.Length(min=1, max=8)),
            # Requests allowed per UTC day: 10 for hobbyist accounts created recently, 50 for the oldest ones
            cv.Optional(CONF_API_LIMIT, default=10): cv.int_range(min=1, max=2000),
            # Requests kept for the "update now" button: the schedule does not use them
            cv.Optional(CONF_RESERVED_CALLS, default=0): cv.int_range(min=0, max=2000),
            # The scheduled updates are spread over [first_update_hour, last_update_hour) of the local day
            cv.Optional(CONF_FIRST_UPDATE_HOUR, default=6): cv.int_range(min=0, max=23),
            cv.Optional(CONF_LAST_UPDATE_HOUR, default=20): cv.int_range(min=1, max=24),
            cv.Optional(CONF_ESTIMATE, default="estimate"): cv.one_of("estimate", "estimate10", "estimate90", lower=True),
            # How much of the forecast is kept (Solcast sends up to 7-14 days)
            cv.Optional(CONF_FORECAST_HOURS, default=48): cv.int_range(min=24, max=336),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _validate,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_api_key(config[CONF_API_KEY]))
    for site in config[CONF_SITES]:
        cg.add(var.add_site(site[CONF_PLANE], site[CONF_RESOURCE_ID]))
    cg.add(var.set_api_limit(config[CONF_API_LIMIT]))
    cg.add(var.set_reserved_calls(config[CONF_RESERVED_CALLS]))
    cg.add(var.set_update_window(config[CONF_FIRST_UPDATE_HOUR], config[CONF_LAST_UPDATE_HOUR]))
    cg.add(var.set_estimate(config[CONF_ESTIMATE]))
    cg.add(var.set_forecast_hours(config[CONF_FORECAST_HOURS]))
