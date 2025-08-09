#include "button.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "BUTTON";
#define BUTTON_GPIO    GPIO_NUM_0

static void (*s_on_press)(void) = NULL;

static void button_task(void *pv)
{
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .pull_down_en = 0,
        .pull_up_en = 1,
    };
    gpio_config(&io_conf);
    bool last_state = false;
    for (;;) {
        bool curr = gpio_get_level(BUTTON_GPIO) == 0;
        if (curr != last_state) {
            ESP_LOGI(TAG, "Button %s", curr ? "PRESSED" : "RELEASED");
        }
        if (curr && !last_state) {
            if (s_on_press) s_on_press();
        }
        last_state = curr;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void button_start(void (*on_press)(void))

{
    s_on_press = on_press;
    xTaskCreate(button_task, "button_task", 2048, NULL, 10, NULL);
}

