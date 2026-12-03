zephyr_library_named(microsdexp)
zephyr_library_sources(${ZEPHYR_CURRENT_MODULE_DIR}/src/microsdexp.c)
zephyr_library_include_directories(${ZEPHYR_CURRENT_MODULE_DIR}/include)
set(MICROSDEXP_INCLUDE_DIR "${ZEPHYR_CURRENT_MODULE_DIR}/include" CACHE PATH
    "I2C microSD Expansion public headers" FORCE)
