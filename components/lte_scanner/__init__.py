"""Receive-only LTE cell scanner for the ESP32-S31."""

from pathlib import Path

from esphome import automation
import esphome.codegen as cg
from esphome.components.esp32 import (
    VARIANT_ESP32S31,
    add_idf_component,
    add_idf_sdkconfig_option,
    include_builtin_idf_component,
    only_on_variant,
)
import esphome.config_validation as cv
from esphome.const import CONF_FREQUENCY, CONF_ID, CONF_TRIGGER_ID

CODEOWNERS = ["@SeByDocKy"]
DEPENDENCIES = ["esp32", "network"]
MULTI_CONF = False

CONF_LTE_SCANNER_ID = "lte_scanner_id"
CONF_CARRIER_ID = "carrier_id"
CONF_CARRIERS = "carriers"
CONF_BANDWIDTH = "bandwidth"
CONF_SCAN_INTERVAL = "scan_interval"
CONF_RETRY_INTERVAL = "retry_interval"
CONF_DUMP_FAILED_READ = "dump_failed_read"
CONF_DUMP_EMPTY_SEARCH = "dump_empty_search"
CONF_MEASUREMENT_GAIN = "measurement_gain"
CONF_MEASUREMENT_TIMEOUT = "measurement_timeout"
CONF_DETECTION_TIMEOUT = "detection_timeout"
CONF_REMEMBER_CELLS = "remember_cells"
CONF_ON_CELL = "on_cell"

lte_scanner_ns = cg.esphome_ns.namespace("lte_scanner")
LteScanner = lte_scanner_ns.class_("LteScanner", cg.Component)
LteCarrier = lte_scanner_ns.class_("LteCarrier")
CellTrigger = lte_scanner_ns.class_(
    "CellTrigger", automation.Trigger.template(cg.std_string, cg.std_string, cg.uint32, cg.uint32, cg.uint16, cg.uint16)
)
SuspendAction = lte_scanner_ns.class_("SuspendAction", automation.Action)
ResumeAction = lte_scanner_ns.class_("ResumeAction", automation.Action)

# resource blocks per bandwidth
BANDWIDTHS = {15000000: 75, 20000000: 100}

CARRIER_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_ID): cv.declare_id(LteCarrier),
        cv.Required(CONF_FREQUENCY): cv.All(cv.frequency, cv.Range(min=2000e6, max=2700e6)),
        cv.Required(CONF_BANDWIDTH): cv.All(cv.frequency, cv.one_of(*BANDWIDTHS, int=True)),
    }
)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(LteScanner),
            cv.Required(CONF_CARRIERS): cv.All(cv.ensure_list(CARRIER_SCHEMA), cv.Length(min=1, max=8)),
            cv.Optional(CONF_SCAN_INTERVAL, default="60s"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_RETRY_INTERVAL, default="30min"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_MEASUREMENT_GAIN, default=60): cv.int_range(min=0, max=79),
            cv.Optional(CONF_MEASUREMENT_TIMEOUT, default="20s"): cv.All(
                cv.positive_time_period_seconds,
                cv.Range(min=cv.TimePeriod(seconds=5), max=cv.TimePeriod(seconds=90)),
            ),
            cv.Optional(CONF_DETECTION_TIMEOUT, default="15min"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_REMEMBER_CELLS, default=True): cv.boolean,
            cv.Optional(CONF_ON_CELL): automation.validate_automation(
                {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(CellTrigger)}
            ),
            cv.Optional(CONF_DUMP_FAILED_READ, default=False): cv.boolean,
            cv.Optional(CONF_DUMP_EMPTY_SEARCH, default=False): cv.boolean,
        }
    ).extend(cv.COMPONENT_SCHEMA),
    only_on_variant(supported=[VARIANT_ESP32S31]),
    cv.only_with_framework("esp-idf"),
)

ACTION_SCHEMA = automation.maybe_simple_id({cv.GenerateID(): cv.use_id(LteScanner)})


@automation.register_action("lte_scanner.suspend", SuspendAction, ACTION_SCHEMA, synchronous=True)
@automation.register_action("lte_scanner.resume", ResumeAction, ACTION_SCHEMA, synchronous=True)
async def lte_scanner_action_to_code(config, action_id, template_arg, args):
    var = cg.new_Pvariable(action_id, template_arg)
    await cg.register_parented(var, config[CONF_ID])
    return var


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_scan_interval(config[CONF_SCAN_INTERVAL]))
    cg.add(var.set_retry_interval(config[CONF_RETRY_INTERVAL]))
    cg.add(var.set_measurement_gain(config[CONF_MEASUREMENT_GAIN]))
    cg.add(var.set_measurement_timeout(config[CONF_MEASUREMENT_TIMEOUT]))
    cg.add(var.set_detection_timeout(config[CONF_DETECTION_TIMEOUT]))
    cg.add(var.set_remember_cells(config[CONF_REMEMBER_CELLS]))
    for conf in config.get(CONF_ON_CELL, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(
            trigger,
            [
                (cg.std_string, "carrier"),
                (cg.std_string, "operator_code"),
                (cg.uint32, "cell_id"),
                (cg.uint32, "previous_cell_id"),
                (cg.uint16, "tac"),
                (cg.uint16, "pci"),
            ],
            conf,
        )
    cg.add(var.set_dump_failed_read(config[CONF_DUMP_FAILED_READ]))
    cg.add(var.set_dump_empty_search(config[CONF_DUMP_EMPTY_SEARCH]))
    for conf in config[CONF_CARRIERS]:
        carrier = cg.new_Pvariable(
            conf[CONF_ID],
            conf[CONF_ID].id,
            int(round(conf[CONF_FREQUENCY] / 1000)),
            BANDWIDTHS[conf[CONF_BANDWIDTH]],
        )
        cg.add(var.add_carrier(carrier))

    # The radio, the decoder, the reserved SRAM and the linker options live in an ESP-IDF component
    add_idf_component(name="lte_radio", path=str(Path(__file__).parent / "idf" / "lte_radio"))
    for name in ("esp_wifi", "esp_phy", "esp_timer", "nvs_flash"):
        include_builtin_idf_component(name)
    add_idf_sdkconfig_option("CONFIG_ESP_PHY_ENABLE_CERT_TEST", True)
    add_idf_sdkconfig_option("CONFIG_ESP_PHY_DEBUG", True)
    add_idf_sdkconfig_option("CONFIG_ESP_PHY_DISABLE_PLL_TRACK", True)
    # Only the lower half of the SRAM is left to the application: keep Wi-Fi small and out of IRAM
    for name in (
        "CONFIG_ESP_WIFI_IRAM_OPT",
        "CONFIG_ESP_WIFI_EXTRA_IRAM_OPT",
        "CONFIG_ESP_WIFI_RX_IRAM_OPT",
        "CONFIG_ESP_WIFI_SLP_IRAM_OPT",
        "CONFIG_ESP_PHY_IRAM_OPT",
    ):
        add_idf_sdkconfig_option(name, False)
