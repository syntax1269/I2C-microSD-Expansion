import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
from esphome.const import (
    CONF_TYPE,
    DEVICE_CLASS_RESTART,
    ENTITY_CATEGORY_CONFIG,
)
from esphome.types import ConfigType

from . import (
    CONF_I2C_MICROSD_EXPANSION_ID,
    DOMAIN,
    I2CMicroSDExpansion,
    i2c_microsd_expansion_ns,
)

DEPENDENCIES = [DOMAIN]

I2CMicroSDExpansionButton = i2c_microsd_expansion_ns.class_(
    "I2CMicroSDExpansionButton", button.Button
)

# The action byte the C++ class switches on.
ACTIONS = {"reboot": 0, "save_config": 1, "sync_clock": 2}


def _parent_schema() -> cv.Schema:
    return cv.Schema(
        {
            cv.GenerateID(CONF_I2C_MICROSD_EXPANSION_ID): cv.use_id(
                I2CMicroSDExpansion
            )
        }
    )


CONFIG_SCHEMA = cv.typed_schema(
    {
        "reboot": button.button_schema(
            I2CMicroSDExpansionButton,
            device_class=DEVICE_CLASS_RESTART,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:restart",
        ).extend(_parent_schema()),
        "save_config": button.button_schema(
            I2CMicroSDExpansionButton,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:content-save",
        ).extend(_parent_schema()),
        "sync_clock": button.button_schema(
            I2CMicroSDExpansionButton,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:clock-check-outline",
        ).extend(_parent_schema()),
    }
)


async def to_code(config: ConfigType) -> None:
    var = await button.new_button(config)
    parent = await cg.get_variable(config[CONF_I2C_MICROSD_EXPANSION_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_action(ACTIONS[config[CONF_TYPE]]))
