# Board wiring override, so the example is not tied to the devkit's 21/22:
#   idf.py -DMICROSDEXAMPLE_SDA=2 -DMICROSDEXAMPLE_SCL=1 build flash monitor
if(DEFINED MICROSDEXAMPLE_SDA)
  add_compile_definitions(MICROSDEXAMPLE_SDA=${MICROSDEXAMPLE_SDA})
endif()
if(DEFINED MICROSDEXAMPLE_SCL)
  add_compile_definitions(MICROSDEXAMPLE_SCL=${MICROSDEXAMPLE_SCL})
endif()

idf_component_register(
    SRCS "app_main.cpp"
    INCLUDE_DIRS "."
    REQUIRES i2c_microsd_expansion
)
