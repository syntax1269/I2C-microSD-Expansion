import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_TYPE,
    DEVICE_CLASS_DATA_SIZE,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_BYTES,
    UNIT_CELSIUS,
    UNIT_HERTZ,
    UNIT_PERCENT,
)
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


def _space_sensor() -> cv.Schema:
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_BYTES,
        device_class=DEVICE_CLASS_DATA_SIZE,
        accuracy_decimals=0,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ).extend(_parent_schema())


def _hertz_sensor() -> cv.Schema:
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_HERTZ,
        device_class=DEVICE_CLASS_FREQUENCY,
        accuracy_decimals=0,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ).extend(_parent_schema())


CONFIG_SCHEMA = cv.typed_schema(
    {
        "card_free_space": _space_sensor(),
        "card_capacity": _space_sensor(),
        "card_used": sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            icon="mdi:sd",
            accuracy_decimals=1,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(_parent_schema()),
        "temperature": sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            device_class=DEVICE_CLASS_TEMPERATURE,
            accuracy_decimals=1,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(_parent_schema()),
        "module_clock": _hertz_sensor(),
        "card_sck": _hertz_sensor(),
    }
)


async def to_code(config: ConfigType) -> None:
    var = await sensor.new_sensor(config)
    parent = await cg.get_variable(config[CONF_I2C_MICROSD_EXPANSION_ID])
    cg.add(getattr(parent, f"set_{config[CONF_TYPE]}_sensor")(var))
