import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_PRESENCE, ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from . import CONF_I2C_MICROSD_EXPANSION_ID, DOMAIN, I2CMicroSDExpansion

DEPENDENCIES = [DOMAIN]

CONFIG_SCHEMA = cv.typed_schema(
    {
        "card_present": binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PRESENCE,
            icon="mdi:sd",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(
            {
                cv.GenerateID(CONF_I2C_MICROSD_EXPANSION_ID): cv.use_id(
                    I2CMicroSDExpansion
                )
            }
        )
    }
)


async def to_code(config: ConfigType) -> None:
    var = await binary_sensor.new_binary_sensor(config)
    parent = await cg.get_variable(config[CONF_I2C_MICROSD_EXPANSION_ID])
    cg.add(parent.set_card_present_binary_sensor(var))
