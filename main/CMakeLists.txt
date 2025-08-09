idf_component_register(SRCS "hello_world_main.c" "display.c" "network.c" "http_client.c" "button.c"
                       PRIV_REQUIRES spi_flash esp_wifi esp_http_client json nvs_flash driver mbedtls esp_timer lwip esp_lcd lvgl espressif__esp_lcd_ili9341
                       INCLUDE_DIRS "")
