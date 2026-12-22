import esphome.codegen as cg
from esphome.components import uart
import esphome.config_validation as cv
from esphome.types import ConfigType

CODEOWNERS = ["@0hax", "@FredM67"]
DOMAIN = "teleinfo"
MULTI_CONF = True

teleinfo_ns = cg.esphome_ns.namespace("teleinfo")
TeleInfo = teleinfo_ns.class_("TeleInfo", cg.PollingComponent, uart.UARTDevice)

CONF_TELEINFO_ID = "teleinfo_id"
CONF_TAG_NAME = "tag_name"
CONF_HISTORICAL_MODE = "historical_mode"
CONF_POWER_ESTIMATION = "power_estimation"
CONF_APPARENT_POWER_TAG = "apparent_power_tag"
CONF_ENERGY_TAGS = "energy_tags"
CONF_SUBSCRIBED_POWER = "subscribed_power"
CONF_DEFAULT_COSPHI = "default_cosphi"
CONF_COSPHI_SAMPLES = "cosphi_samples"
CONF_COSPHI_MIN_ENERGY = "cosphi_min_energy"
CONF_FUSION_TAU = "fusion_tau"
CONF_FUSION_MAX_GAIN = "fusion_max_gain"
CONF_FUSION_INJECTION_POWER = "fusion_injection_power"
CONF_FUSION_MIN_POWER = "fusion_min_power"

# Tags of the virtual sensors fed by the estimators (see teleinfo.h)
VTAG_COSPHI = "cosphi"
VTAG_P_COSPHI = "active_power_cosphi"
VTAG_P_EDGE = "active_power_edge"
VTAG_P_FUSION = "active_power_fusion"

POWER_ESTIMATION_SCHEMA = cv.Schema(
    {
        # Defaults depend on the TIC mode and are filled in by _fill_estimation_defaults()
        cv.Optional(CONF_APPARENT_POWER_TAG): cv.string_strict,
        cv.Optional(CONF_ENERGY_TAGS): cv.ensure_list(cv.string_strict),
        cv.Optional(CONF_SUBSCRIBED_POWER): cv.int_range(min=1000, max=36000),
        cv.Optional(CONF_DEFAULT_COSPHI, default=0.85): cv.float_range(
            min=0.05, max=1.0
        ),
        cv.Optional(CONF_COSPHI_SAMPLES, default=12): cv.int_range(min=2, max=12),
        cv.Optional(CONF_COSPHI_MIN_ENERGY, default=4): cv.int_range(min=1, max=20),
        cv.Optional(CONF_FUSION_TAU, default="20s"): cv.All(
            cv.positive_time_period_seconds,
            cv.Range(min=cv.TimePeriod(seconds=1), max=cv.TimePeriod(seconds=600)),
        ),
        cv.Optional(CONF_FUSION_MAX_GAIN, default=3.0): cv.float_range(min=1.0, max=10.0),
        cv.Optional(CONF_FUSION_INJECTION_POWER, default=60.0): cv.float_range(
            min=0.0, max=5000.0
        ),
        cv.Optional(CONF_FUSION_MIN_POWER, default=15.0): cv.float_range(
            min=1.0, max=500.0
        ),
    }
)


def _fill_estimation_defaults(config: ConfigType) -> ConfigType:
    if CONF_POWER_ESTIMATION not in config:
        return config
    config = dict(config)
    est = dict(config[CONF_POWER_ESTIMATION])
    historical = config[CONF_HISTORICAL_MODE]
    est.setdefault(CONF_APPARENT_POWER_TAG, "PAPP" if historical else "SINSTS")
    est.setdefault(CONF_ENERGY_TAGS, ["BASE"] if historical else ["EAST"])
    config[CONF_POWER_ESTIMATION] = est
    return config


TELEINFO_LISTENER_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_TELEINFO_ID): cv.use_id(TeleInfo),
        cv.Required(CONF_TAG_NAME): cv.string,
    }
)


CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(TeleInfo),
            cv.Optional(CONF_HISTORICAL_MODE, default=False): cv.boolean,
            cv.Optional(CONF_POWER_ESTIMATION): POWER_ESTIMATION_SCHEMA,
        }
    )
    .extend(cv.polling_component_schema("60s"))
    .extend(uart.UART_DEVICE_SCHEMA)
)
CONFIG_SCHEMA = cv.All(CONFIG_SCHEMA, _fill_estimation_defaults)


def _final_validate(config: ConfigType) -> ConfigType:
    # Historical mode runs at 1200 baud, standard mode at 9600 baud.
    baud_rate = 1200 if config[CONF_HISTORICAL_MODE] else 9600
    uart.final_validate_device_schema(
        "teleinfo",
        baud_rate=baud_rate,
        framing=uart.Framing.F_7E1,
    )(config)
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config: ConfigType) -> None:
    var = await uart.new_uart_component(config, config[CONF_HISTORICAL_MODE])

    if CONF_POWER_ESTIMATION in config:
        est = config[CONF_POWER_ESTIMATION]
        cg.add(
            var.enable_power_estimation(
                est[CONF_APPARENT_POWER_TAG],
                int(round(est[CONF_DEFAULT_COSPHI] * 100)),
                est[CONF_COSPHI_SAMPLES],
                est[CONF_COSPHI_MIN_ENERGY],
            )
        )
        cg.add(
            var.configure_fusion(
                est[CONF_FUSION_TAU].total_seconds,
                est[CONF_FUSION_MAX_GAIN],
                est[CONF_FUSION_INJECTION_POWER],
                est[CONF_FUSION_MIN_POWER],
            )
        )
        for tag in est[CONF_ENERGY_TAGS]:
            cg.add(var.add_energy_tag(tag))
        if CONF_SUBSCRIBED_POWER in est:
            cg.add(var.set_subscribed_power(est[CONF_SUBSCRIBED_POWER]))
