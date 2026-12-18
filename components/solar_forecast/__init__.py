"""Shared interface for PV forecast providers (open_meteo, forecast_solar, ...).

This component only declares the abstract C++ class that providers implement and
that consumers (e.g. battery_planner) read. It has no YAML configuration.
"""
import esphome.codegen as cg

CODEOWNERS = ["@SeByDocKy"]

solar_forecast_ns = cg.esphome_ns.namespace("solar_forecast")
SolarForecastProvider = solar_forecast_ns.class_("SolarForecastProvider")
