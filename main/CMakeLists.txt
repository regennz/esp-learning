idf_component_register(SRCS "hello_world_main.c"
                       PRIV_REQUIRES spi_flash esp_wifi esp_http_client json nvs_flash driver mbedtls esp_timer lwip
                       INCLUDE_DIRS "")
