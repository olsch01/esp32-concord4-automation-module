"""Concord 4 alarm state from the SuperBus. Receive only: there is no code here that can transmit."""
import esphome.codegen as cg
from esphome.components import binary_sensor, edge_sniffer, text_sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_NUMBER,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_PROBLEM,
    ENTITY_CATEGORY_DIAGNOSTIC,
)

DEPENDENCIES = ["edge_sniffer"]
AUTO_LOAD = ["binary_sensor", "text_sensor"]

CONF_SNIFFER_ID = "sniffer_id"
CONF_PARTITION = "partition"
CONF_ZONES = "zones"
CONF_ALARM_STATE = "alarm_state"
CONF_DISPLAY = "display"
CONF_LAST_EVENT = "last_event"
CONF_ZONE_PROBLEMS = "zone_problems"
CONF_CHIME = "chime"
CONF_BUS_ONLINE = "bus_online"
CONF_UNIT_PROBLEM = "unit_problem"

ns = cg.esphome_ns.namespace("concord_superbus")
ConcordSuperbus = ns.class_("ConcordSuperbus", cg.Component)

TEXTS = (CONF_ALARM_STATE, CONF_DISPLAY, CONF_LAST_EVENT, CONF_ZONE_PROBLEMS)
BINARIES = (CONF_CHIME, CONF_BUS_ONLINE, CONF_UNIT_PROBLEM)


def _unique_zones(zones):
    numbers = [z[CONF_NUMBER] for z in zones]
    if len(set(numbers)) != len(numbers):
        raise cv.Invalid("Each zone number can be listed only once")
    return zones


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ConcordSuperbus),
        cv.GenerateID(CONF_SNIFFER_ID): cv.use_id(edge_sniffer.EdgeSniffer),
        cv.Optional(CONF_PARTITION, default=1): cv.int_range(min=1, max=6),
        cv.Optional(CONF_ZONES, default=[]): cv.All(
            cv.ensure_list(
                binary_sensor.binary_sensor_schema().extend(
                    {cv.Required(CONF_NUMBER): cv.int_range(min=1, max=999)}
                )
            ),
            _unique_zones,
        ),
        cv.Optional(CONF_ALARM_STATE): text_sensor.text_sensor_schema(icon="mdi:shield-home"),
        cv.Optional(CONF_DISPLAY): text_sensor.text_sensor_schema(icon="mdi:dialpad"),
        cv.Optional(CONF_LAST_EVENT): text_sensor.text_sensor_schema(icon="mdi:alert-circle-outline"),
        cv.Optional(CONF_ZONE_PROBLEMS): text_sensor.text_sensor_schema(icon="mdi:alert-outline"),
        cv.Optional(CONF_CHIME): binary_sensor.binary_sensor_schema(icon="mdi:bell"),
        cv.Optional(CONF_BUS_ONLINE): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_CONNECTIVITY, entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
        cv.Optional(CONF_UNIT_PROBLEM): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM, entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    sniffer = await cg.get_variable(config[CONF_SNIFFER_ID])
    var = cg.new_Pvariable(config[CONF_ID], sniffer, config[CONF_PARTITION])
    await cg.register_component(var, config)
    for zone in config[CONF_ZONES]:
        cg.add(var.add_zone(zone[CONF_NUMBER], await binary_sensor.new_binary_sensor(zone)))
    for key in TEXTS:
        if key in config:
            cg.add(getattr(var, "set_" + key)(await text_sensor.new_text_sensor(config[key])))
    for key in BINARIES:
        if key in config:
            cg.add(getattr(var, "set_" + key)(await binary_sensor.new_binary_sensor(config[key])))
