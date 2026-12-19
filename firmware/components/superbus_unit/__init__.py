"""Takes part in the SuperBus as an automation unit. With dry_run (the default) no pin is ever driven."""
import esphome.codegen as cg
from esphome.components import (
    alarm_control_panel, binary_sensor, button, concord_superbus, edge_sniffer, sensor, switch, text, text_sensor, time,
)
from esphome.components.esp32 import include_builtin_idf_component
import esphome.config_validation as cv
from esphome.const import CONF_ID, ENTITY_CATEGORY_CONFIG, ENTITY_CATEGORY_DIAGNOSTIC, STATE_CLASS_MEASUREMENT

DEPENDENCIES = ["esp32", "edge_sniffer", "concord_superbus"]
AUTO_LOAD = ["alarm_control_panel", "binary_sensor", "button", "sensor", "switch", "text", "text_sensor"]

CONF_SNIFFER_ID = "sniffer_id"
CONF_DECODER_ID = "decoder_id"
CONF_RX_PIN = "rx_pin"
CONF_TX_PIN = "tx_pin"
CONF_ENABLE_PIN = "enable_pin"
CONF_DRY_RUN = "dry_run"
CONF_SHADOW_UNIT = "shadow_unit"
CONF_SERIAL = "serial"
CONF_JOIN = "join"
CONF_STATUS = "status"
CONF_REPLY_TIME = "slowest_reply"
CONF_MISSED = "missed_replies"
CONF_PROBLEM = "problem"
CONF_ALARM = "alarm_panel"
CONF_LAST_COMMAND = "last_command"
CONF_CLOCK = "set_clock"
CONF_CLOCK_CODE = "code"
CONF_CLOCK_BUTTON = "button"
CONF_TIME_ID = "time_id"

ns = cg.esphome_ns.namespace("superbus_unit")
SuperbusUnit = ns.class_("SuperbusUnit", cg.Component)
JoinSwitch = ns.class_("JoinSwitch", switch.Switch)
SuperbusAlarm = ns.class_("SuperbusAlarm", alarm_control_panel.AlarmControlPanel)
ClockCode = ns.class_("ClockCode", text.Text)
SetClockButton = ns.class_("SetClockButton", button.Button)

# The C6's boot ROM prints on GPIO16. 4, 5, 8, 9 and 15 set the boot mode; 12 and 13 are USB; 3 and 14 run the antenna.
# 18 to 23 are pulled up at reset, which fights the pull-down that keeps the transmitter off.
UNSAFE = {3, 4, 5, 8, 9, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23}


def _output_pin(value):
    value = cv.int_range(min=0, max=30)(value)
    if value in UNSAFE:
        raise cv.Invalid("GPIO%d isn't safe for bus output on the XIAO ESP32-C6; use 0, 1 or 2" % value)
    return value


def _serial(value):
    value = cv.string_strict(value).lower()
    if len(value) != 6 or any(c not in "0123456789abcdef" for c in value) or value in ("000000", "ffffff"):
        raise cv.Invalid("Six hex digits, not all 0 or all F")
    return value


def _validate(config):
    if config[CONF_DRY_RUN]:
        if CONF_SHADOW_UNIT not in config:
            raise cv.Invalid("dry_run needs shadow_unit: the real automation unit to imitate silently")
        for key in (CONF_TX_PIN, CONF_ENABLE_PIN, CONF_JOIN, CONF_ALARM, CONF_CLOCK):
            if key in config:
                raise cv.Invalid("dry_run never transmits, so leave out %s" % key)
        return config
    if CONF_SHADOW_UNIT in config:
        raise cv.Invalid("shadow_unit is only for dry_run: it would talk over the real unit")
    for key in (CONF_TX_PIN, CONF_ENABLE_PIN, CONF_JOIN):
        if key not in config:
            raise cv.Invalid("%s is required when dry_run is off" % key)
    if len({config[CONF_RX_PIN], config[CONF_TX_PIN], config[CONF_ENABLE_PIN]}) != 3:
        raise cv.Invalid("rx_pin, tx_pin and enable_pin must be different")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(SuperbusUnit),
            cv.GenerateID(CONF_SNIFFER_ID): cv.use_id(edge_sniffer.EdgeSniffer),
            cv.GenerateID(CONF_DECODER_ID): cv.use_id(concord_superbus.ConcordSuperbus),
            cv.Required(CONF_RX_PIN): cv.int_range(min=0, max=30),
            cv.Optional(CONF_TX_PIN): _output_pin,
            cv.Optional(CONF_ENABLE_PIN): _output_pin,
            cv.Optional(CONF_DRY_RUN, default=True): cv.boolean,
            cv.Optional(CONF_SHADOW_UNIT): cv.int_range(min=0, max=15),
            cv.Optional(CONF_SERIAL): _serial,
            # Once the panel has learned our unit, it reports a bus failure whenever we're silent, so Join keeps its last
            # setting across restarts (on the very first start too). Turning it off keeps it off.
            cv.Optional(CONF_JOIN): switch.switch_schema(
                JoinSwitch, icon="mdi:lan-connect", entity_category=ENTITY_CATEGORY_CONFIG,
                default_restore_mode="RESTORE_DEFAULT_ON",
            ),
            # Arm stay, arm away, and disarm with a code. The code isn't stored anywhere.
            cv.Optional(CONF_ALARM): alarm_control_panel.alarm_control_panel_schema(SuperbusAlarm),
            cv.Optional(CONF_LAST_COMMAND): text_sensor.text_sensor_schema(icon="mdi:shield-key-outline"),
            # Set the panel clock from internet time, if it is more than a minute off. Master code typed each time.
            cv.Optional(CONF_CLOCK): cv.Schema(
                {
                    cv.GenerateID(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
                    cv.Required(CONF_CLOCK_CODE): text.text_schema(ClockCode, icon="mdi:form-textbox-password",
                                                                   mode="PASSWORD"),
                    cv.Required(CONF_CLOCK_BUTTON): button.button_schema(SetClockButton, icon="mdi:clock-edit-outline"),
                }
            ),
            # On while Join is on but we aren't joined (after 30 s), or a safety check stopped us.
            cv.Optional(CONF_PROBLEM): binary_sensor.binary_sensor_schema(
                device_class="problem", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
            cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
                icon="mdi:lan", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
            cv.Optional(CONF_REPLY_TIME): sensor.sensor_schema(
                unit_of_measurement="µs", accuracy_decimals=0, state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_MISSED): sensor.sensor_schema(
                accuracy_decimals=0, state_class=STATE_CLASS_MEASUREMENT, entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _validate,
)


async def to_code(config):
    include_builtin_idf_component("esp_driver_uart")
    var = cg.new_Pvariable(
        config[CONF_ID], await cg.get_variable(config[CONF_SNIFFER_ID]), await cg.get_variable(config[CONF_DECODER_ID])
    )
    await cg.register_component(var, config)
    cg.add(var.set_rx_pin(config[CONF_RX_PIN]))
    if config[CONF_DRY_RUN]:
        cg.add(var.set_shadow_unit(config[CONF_SHADOW_UNIT]))
    else:
        cg.add_define("SUPERBUS_UNIT_TRANSMIT")  # without this the transmit code isn't compiled at all
        cg.add(var.set_output_pins(config[CONF_TX_PIN], config[CONF_ENABLE_PIN]))
        join = await switch.new_switch(config[CONF_JOIN], var)
        cg.add(var.set_join_switch(join))
    if CONF_SERIAL in config:
        cg.add(var.set_serial(int(config[CONF_SERIAL], 16)))
    if CONF_STATUS in config:
        cg.add(var.set_status(await text_sensor.new_text_sensor(config[CONF_STATUS])))
    if CONF_REPLY_TIME in config:
        cg.add(var.set_slowest_reply(await sensor.new_sensor(config[CONF_REPLY_TIME])))
    if CONF_ALARM in config:
        cg.add(var.set_alarm(await alarm_control_panel.new_alarm_control_panel(config[CONF_ALARM], var)))
    if CONF_LAST_COMMAND in config:
        cg.add(var.set_last_command(await text_sensor.new_text_sensor(config[CONF_LAST_COMMAND])))
    if CONF_PROBLEM in config:
        cg.add(var.set_problem(await binary_sensor.new_binary_sensor(config[CONF_PROBLEM])))
    if CONF_MISSED in config:
        cg.add(var.set_missed_replies(await sensor.new_sensor(config[CONF_MISSED])))
    if CONF_CLOCK in config:
        clock = config[CONF_CLOCK]
        code = cg.new_Pvariable(clock[CONF_CLOCK_CODE][CONF_ID], var)
        await text.register_text(code, clock[CONF_CLOCK_CODE], min_length=0, max_length=4)
        press = await button.new_button(clock[CONF_CLOCK_BUTTON], var)
        cg.add(var.set_clock_entities(code, press, await cg.get_variable(clock[CONF_TIME_ID])))
