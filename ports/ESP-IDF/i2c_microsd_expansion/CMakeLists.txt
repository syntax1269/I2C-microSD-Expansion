idf_component_register(
    SRCS "src/I2C_microSD_Expansion.cpp"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_timer esp_rom freertos log
)

set_target_properties(${COMPONENT_LIB} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
