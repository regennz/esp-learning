#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "network.h"
#include "display.h"
#include "button.h"
#include "http_client.h"

static const char *TAG = "MAGIC_CARD";

static void fetch_task(void *pv)
{
    http_fetch_random_card();
    vTaskDelete(NULL);
}

static void on_button(void)
{
    xTaskCreate(fetch_task, "fetch_card", 8192, NULL, 5, NULL);
}

void app_main(void)
{
    ESP_LOGI(TAG, "ESP32 Magic Card Randomizer");
    ESP_LOGI(TAG, "Press the BOOT button (GPIO0) to get a random Magic card!");

    network_init_and_wait();
    display_init_and_start();
    button_start(on_button);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

