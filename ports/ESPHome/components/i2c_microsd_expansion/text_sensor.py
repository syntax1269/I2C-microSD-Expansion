import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_TYPE, ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from . import CONF_I2C_MICROSD_EXPANSION_ID, DOMAIN, I2CMicroSDExpansion

DEPENDENCIES = [DOMAIN]


def _parent_schema() -> cv.Schema:
    return cv.Schema(
        {
            cv.GenerateID(CONF_I2C_MICROSD_EXPANSION_ID): cv.use_id(
                I2CMicroSDExpansion
            )
        }
    )


_CONF_SCHEMA = text_sensor.text_sensor_schema(
    icon="mdi:information-outline",
    entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
).extend(_parent_schema())

CONFIG_SCHEMA = cv.typed_schema(
    {
        "firmware_version": _CONF_SCHEMA,
        "card_type": _CONF_SCHEMA,
        "volume_name": _CONF_SCHEMA,
        "features": text_sensor.text_sensor_schema(
            icon="mdi:format-list-checks",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(_parent_schema()),
    }
)


async def to_code(config: ConfigType) -> None:
    var = await text_sensor.new_text_sensor(config)
    parent = await cg.get_variable(config[CONF_I2C_MICROSD_EXPANSION_ID])
    cg.add(getattr(parent, f"set_{config[CONF_TYPE]}_text_sensor")(var))
