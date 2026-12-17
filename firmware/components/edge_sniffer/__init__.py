"""Receive-only logic-edge sniffer: hardware-timestamps edges and streams them over TCP."""
import esphome.codegen as cg
from esphome.components import sensor, socket
from esphome.components.esp32 import include_builtin_idf_component
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_PORT,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
)

DEPENDENCIES = ["esp32", "network"]
AUTO_LOAD = ["sensor", "socket"]

CONF_RX_PIN = "rx_pin"
CONF_TOKEN = "token"
CONF_EDGE_RATE = "edge_rate"
CONF_SHORTEST_PULSE = "shortest_pulse"
CONF_DROPPED = "dropped_edges"

ns = cg.esphome_ns.namespace("edge_sniffer")
EdgeSniffer = ns.class_("EdgeSniffer", cg.Component)


def _diag(unit, decimals):
    return sensor.sensor_schema(
        unit_of_measurement=unit,
        accuracy_decimals=decimals,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    )


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(EdgeSniffer),
            cv.Required(CONF_RX_PIN): cv.int_range(min=0, max=30),
            cv.Required(CONF_TOKEN): cv.All(cv.string_strict, cv.Length(min=16, max=64)),
            cv.Optional(CONF_PORT, default=2485): cv.port,
            cv.Optional(CONF_EDGE_RATE): _diag("edges/s", 0),
            cv.Optional(CONF_SHORTEST_PULSE): _diag("µs", 2),
            cv.Optional(CONF_DROPPED): _diag("edges", 0),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    socket.consume_sockets(2, "edge_sniffer"),
)


async def to_code(config):
    include_builtin_idf_component("esp_driver_mcpwm")
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_rx_pin(config[CONF_RX_PIN]))
    cg.add(var.set_port(config[CONF_PORT]))
    cg.add(var.set_token(config[CONF_TOKEN]))
    for key, setter in (
        (CONF_EDGE_RATE, var.set_edge_rate),
        (CONF_SHORTEST_PULSE, var.set_shortest_pulse),
        (CONF_DROPPED, var.set_dropped),
    ):
        if key in config:
            cg.add(setter(await sensor.new_sensor(config[key])))
