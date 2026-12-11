"""I²C microSD Expansion module for ESPHome.

The component finds the module on its own: no I²C address is required in the
configuration. `setup()` scans `0x6A`-`0x6F`, accepts only a module that answers
with a revision-2 STATUS frame and a plausible identification banner, then reads
the CAPABILITIES frame and takes its path and block limits from it.
"""

import esphome.codegen as cg
from esphome.components import i2c
from esphome.components import time as time_
from esphome.components.i2c import I2CBus
import esphome.config_validation as cv
from esphome.const import (
    CONF_ADDRESS,
    CONF_I2C_ID,
    CONF_ID,
    CONF_TIME_ID,
    CONF_UPDATE_INTERVAL,
)
from esphome.types import ConfigType

CODEOWNERS = ["@syntax1269"]
DEPENDENCIES = ["i2c"]
AUTO_LOAD = ["binary_sensor", "button", "sensor", "text_sensor"]
MULTI_CONF = True

DOMAIN = "i2c_microsd_expansion"

# The key every entity platform uses to find its parent module.
CONF_I2C_MICROSD_EXPANSION_ID = "i2c_microsd_expansion_id"
# Keep the module's FAT timestamp clock aligned with an ESPHome time source.
CONF_SYNC_TIME = "sync_time"

i2c_microsd_expansion_ns = cg.esphome_ns.namespace("i2c_microsd_expansion")
I2CMicroSDExpansion = i2c_microsd_expansion_ns.class_(
    "I2CMicroSDExpansion", cg.PollingComponent
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(I2CMicroSDExpansion),
        cv.GenerateID(CONF_I2C_ID): cv.use_id(I2CBus),
        # Optional on purpose: discovery is the default, a fixed address is the
        # override for a module that was re-addressed to something unusual.
        cv.Optional(CONF_ADDRESS): cv.i2c_address,
        cv.Optional(CONF_UPDATE_INTERVAL, default="60s"): cv.update_interval,
        cv.Optional(CONF_TIME_ID): cv.use_id(time_.RealTimeClock),
        cv.Optional(CONF_SYNC_TIME, default=True): cv.boolean,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await cg.add_variable(var.set_i2c_bus, config[CONF_I2C_ID])
    if CONF_ADDRESS in config:
        cg.add(var.set_address(config[CONF_ADDRESS]))
    cg.add(var.set_sync_time(config[CONF_SYNC_TIME]))
    if CONF_TIME_ID in config:
        clock = await cg.get_variable(config[CONF_TIME_ID])
        cg.add(var.set_time(clock))
