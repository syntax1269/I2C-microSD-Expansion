idf_component_register(
    SRCS "app_main.cpp"
    INCLUDE_DIRS "."
    REQUIRES i2c_microsd_expansion esp_http_server esp_wifi esp_event esp_netif nvs_flash
)
