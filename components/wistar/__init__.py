"""Emulates Wistar / Alpha 433 MHz blind remotes on an ESP8266/ESP8285."""

from esphome import automation, pins
import esphome.codegen as cg
from esphome.components import cover
from esphome.components.esp8266.const import reserve_preferences
import esphome.config_validation as cv
from esphome.const import CONF_ADDRESS, CONF_COMMAND, CONF_ID, CONF_RX_PIN, CONF_TRIGGER_ID, CONF_TX_PIN

DEPENDENCIES = ["cover"]

CONF_REMOTES = "remotes"
CONF_FOLLOW = "follow"
CONF_CHANNEL = "channel"
CONF_COVER = "cover"
CONF_ON_HEARD = "on_heard"

wistar_ns = cg.esphome_ns.namespace("wistar")
WistarRadio = wistar_ns.class_("WistarRadio", cg.Component)
WistarRemote = wistar_ns.class_("WistarRemote")
SendAction = wistar_ns.class_("SendAction", automation.Action)
Command = wistar_ns.enum("Command")
# x: command name, header: one bit per channel, counter: the remote's press counter
HeardTrigger = wistar_ns.class_(
    "HeardTrigger", automation.Trigger.template(cg.std_string, cg.uint8, cg.uint8)
)

COMMANDS = {
    "UP": Command.CMD_UP,
    "STOP": Command.CMD_STOP,
    "DOWN": Command.CMD_DOWN,
    "PAIR": Command.CMD_PAIR,
}


def validate_address(value):
    value = cv.hex_uint32_t(value)
    if value > 0xFFFFFF or value & 0xFF != 0xFF or value == 0xFFFFFF:
        raise cv.Invalid("must be 24 bits and end in 0xFF, for example 0x5A3CFF")
    return value


def validate_unique_addresses(config):
    addresses = [remote[CONF_ADDRESS] for remote in config[CONF_REMOTES]]
    if len(set(addresses)) != len(addresses):
        raise cv.Invalid("every remote needs a different address")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(WistarRadio),
            cv.Required(CONF_TX_PIN): pins.internal_gpio_output_pin_schema,
            cv.Required(CONF_RX_PIN): pins.internal_gpio_input_pin_schema,
            cv.Required(CONF_REMOTES): cv.ensure_list(
                {
                    cv.Required(CONF_ID): cv.declare_id(WistarRemote),
                    cv.Required(CONF_ADDRESS): validate_address,
                }
            ),
            # Covers whose shown position follows presses on an original remote.
            cv.Optional(CONF_FOLLOW, default=[]): cv.ensure_list(
                {
                    cv.Required(CONF_ADDRESS): cv.All(cv.hex_uint32_t, cv.Range(max=0xFFFFFF)),
                    cv.Required(CONF_CHANNEL): cv.int_range(min=1, max=8),
                    cv.Required(CONF_COVER): cv.use_id(cover.Cover),
                }
            ),
            cv.Optional(CONF_ON_HEARD): automation.validate_automation(
                {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(HeardTrigger)}
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    validate_unique_addresses,
    cv.only_on_esp8266,
)


async def to_code(config):
    radio = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(radio, config)
    cg.add(radio.set_tx_pin(await cg.gpio_pin_expression(config[CONF_TX_PIN])))
    cg.add(radio.set_rx_pin(await cg.gpio_pin_expression(config[CONF_RX_PIN])))
    for remote in config[CONF_REMOTES]:
        var = cg.new_Pvariable(remote[CONF_ID], radio, remote[CONF_ADDRESS])
        cg.add(radio.add_remote(var))
    for follow in config[CONF_FOLLOW]:
        target = await cg.get_variable(follow[CONF_COVER])
        cg.add(radio.follow(follow[CONF_ADDRESS], 1 << (follow[CONF_CHANNEL] - 1), target))
    for conf in config.get(CONF_ON_HEARD, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], radio)
        await automation.build_automation(
            trigger, [(cg.std_string, "x"), (cg.uint8, "header"), (cg.uint8, "counter")], conf
        )
    reserve_preferences(len(config[CONF_REMOTES]), 1, True)


@automation.register_action(
    "wistar.send",
    SendAction,
    cv.Schema(
        {
            cv.Required(CONF_ID): cv.use_id(WistarRemote),
            cv.Required(CONF_COMMAND): cv.enum(COMMANDS, upper=True),
        }
    ),
    synchronous=True,
)
async def send_action_to_code(config, action_id, template_arg, args):
    remote = await cg.get_variable(config[CONF_ID])
    return cg.new_Pvariable(action_id, template_arg, remote, config[CONF_COMMAND])
