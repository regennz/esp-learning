/*
 * SPDX-FileCopyrightText: 2010-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_http_client.h"
#include "cJSON.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_ili9341.h"
#include "lvgl.h"
#include "esp_crt_bundle.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include <time.h>
#include <sys/time.h>
#include "wifi_config.h"

static const char *TAG = "MAGIC_CARD";
#define MAXIMUM_RETRY  5

// Button configuration
#define BUTTON_GPIO    GPIO_NUM_0  // GPIO0 (BOOT button on most ESP32 dev boards)

// Event group to signal when we are connected
static EventGroupHandle_t s_wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static int s_retry_num = 0;

// HTTP client handle
static esp_http_client_handle_t client;

// Forward declarations for LVGL/display
static void lvgl_init_display(void);
static void ui_task(void *pv);
static void ui_post_card_text(const char *text);

// UI queue to send new text from fetch task to LVGL task
static QueueHandle_t s_ui_queue = NULL; // queue of char* (heap-allocated strings)

// LVGL/Display globals
static esp_lcd_panel_io_handle_t s_lcd_io = NULL;
static esp_lcd_panel_handle_t s_lcd_panel = NULL;
static lv_disp_draw_buf_t s_lvgl_draw_buf;
static lv_disp_t *s_lvgl_disp = NULL;
static lv_obj_t *s_label = NULL;
static esp_timer_handle_t s_lvgl_tick_timer = NULL;

// Map Kconfig options
#define LCD_SPI_HOST         CONFIG_LCD_SPI_HOST
#define LCD_HRES             CONFIG_LCD_HRES
#define LCD_VRES             CONFIG_LCD_VRES
#define LCD_PIN_SCLK         CONFIG_LCD_PIN_SCLK
#define LCD_PIN_MOSI         CONFIG_LCD_PIN_MOSI
#define LCD_PIN_MISO         CONFIG_LCD_PIN_MISO
#define LCD_PIN_CS           CONFIG_LCD_PIN_CS
#define LCD_PIN_DC           CONFIG_LCD_PIN_DC
#define LCD_PIN_RST          CONFIG_LCD_PIN_RST
#define LCD_PIN_BL           CONFIG_LCD_PIN_BL
#define LCD_SPI_CLOCK_HZ     CONFIG_LCD_SPI_CLOCK_HZ

// Function declarations
static void event_handler(void* arg, esp_event_base_t event_base,
                         int32_t event_id, void* event_data);
static void wifi_init_sta(void);
static void initialize_sntp_and_wait(void);
static void button_task(void *pvParameter);
static void fetch_random_card_task(void *pvParameter);
static esp_err_t http_event_handler(esp_http_client_event_t *evt);
// tests/diagnostics removed

typedef struct {
    char *buffer;
    int capacity;
    int length;
    int max_capacity;
} response_accumulator_t;

// HTTP event handler: logs by default; if user_data is provided (response_accumulator_t*), it accumulates body safely
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    switch(evt->event_id) {
        case HTTP_EVENT_ERROR:
            ESP_LOGI(TAG, "HTTP Client Error");
            break;
        case HTTP_EVENT_ON_CONNECTED:
            ESP_LOGI(TAG, "HTTP Client Connected");
            break;
        case HTTP_EVENT_HEADER_SENT:
            ESP_LOGI(TAG, "HTTP Client Header Sent");
            break;
        case HTTP_EVENT_ON_HEADER:
            ESP_LOGI(TAG, "HTTP Client Header: %.*s", evt->data_len, (char*)evt->data);
            break;
        case HTTP_EVENT_ON_DATA: {
            ESP_LOGI(TAG, "HTTP Client Data Received, len=%d", evt->data_len);
            if (evt->user_data != NULL && evt->data && evt->data_len > 0) {
                response_accumulator_t *acc = (response_accumulator_t *)evt->user_data;
                if (acc->buffer == NULL) {
                    acc->capacity = evt->data_len + 1024;
                    if (acc->capacity > acc->max_capacity) acc->capacity = acc->max_capacity;
                    acc->buffer = (char *)malloc(acc->capacity);
                    acc->length = 0;
                }
                if (acc->buffer) {
                    if (acc->length + evt->data_len + 1 > acc->capacity) {
                        int new_capacity = acc->capacity * 2;
                        while (acc->length + evt->data_len + 1 > new_capacity) new_capacity *= 2;
                        if (new_capacity > acc->max_capacity) new_capacity = acc->max_capacity;
                        if (new_capacity > acc->capacity) {
                            char *new_buf = (char *)realloc(acc->buffer, new_capacity);
                            if (new_buf) {
                                acc->buffer = new_buf;
                                acc->capacity = new_capacity;
                            }
                        }
                    }
                    int copy_len = evt->data_len;
                    if (acc->length + copy_len + 1 > acc->capacity) {
                        copy_len = acc->capacity - acc->length - 1;
                    }
                    if (copy_len > 0) {
                        memcpy(acc->buffer + acc->length, evt->data, copy_len);
                        acc->length += copy_len;
                        acc->buffer[acc->length] = '\0';
                    }
                }
            }
            break;
        }
        case HTTP_EVENT_ON_FINISH:
            ESP_LOGI(TAG, "HTTP Client Finished");
            break;
        case HTTP_EVENT_DISCONNECTED:
            ESP_LOGI(TAG, "HTTP Client Disconnected");
            break;
        case HTTP_EVENT_ON_HEADERS_COMPLETE:
            ESP_LOGI(TAG, "HTTP Client Headers Complete");
            break;
        case HTTP_EVENT_ON_STATUS_CODE:
            ESP_LOGI(TAG, "HTTP Client Status Code: %d", evt->data_len);
            break;
        case HTTP_EVENT_REDIRECT:
            ESP_LOGI(TAG, "HTTP Client Redirect");
            break;
        default:
            ESP_LOGI(TAG, "HTTP Client Event: %d", evt->event_id);
            break;
    }
    return ESP_OK;
}

// WiFi event handler
static void event_handler(void* arg, esp_event_base_t event_base,
                         int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_num < MAXIMUM_RETRY) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGI(TAG, "retry to connect to the AP");
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
        ESP_LOGI(TAG,"connect to the AP fail");
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

// Initialize WiFi station mode
static void wifi_init_sta(void)
{
    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &event_handler,
                                                        NULL,
                                                        &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &event_handler,
                                                        NULL,
                                                        &instance_got_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                .capable = true,
                .required = false
            },
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA) );
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config) );
    ESP_ERROR_CHECK(esp_wifi_start() );

    ESP_LOGI(TAG, "wifi_init_sta finished.");

    /* Waiting until either the connection is established (WIFI_CONNECTED_BIT) or connection failed for the maximum
     * number of re-tries (WIFI_FAIL_BIT). The bits are set by event_handler() (see above) */
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
            WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
            pdFALSE,
            pdFALSE,
            portMAX_DELAY);

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "connected to ap SSID:%s password:%s",
                 WIFI_SSID, WIFI_PASS);
    } else if (bits & WIFI_FAIL_BIT) {
        ESP_LOGI(TAG, "Failed to connect to SSID:%s, password:%s",
                 WIFI_SSID, WIFI_PASS);
    } else {
        ESP_LOGE(TAG, "UNEXPECTED EVENT");
    }
}

// Initialize SNTP and wait until time is set (needed for TLS cert validation)
static void initialize_sntp_and_wait(void)
{
    // Configure SNTP
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    // Use pool.ntp.org by default
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();

    // Wait for time to be set
    const int64_t max_wait_ms = 10000; // 10 seconds max
    int64_t start = esp_timer_get_time() / 1000;
    while (true) {
        time_t now = 0;
        struct tm timeinfo = {0};
        time(&now);
        localtime_r(&now, &timeinfo);
        if (timeinfo.tm_year >= (2016 - 1900)) { // time set (>= 2016)
            ESP_LOGI(TAG, "SNTP time set: %s", asctime(&timeinfo));
            break;
        }
        if (((esp_timer_get_time() / 1000) - start) > max_wait_ms) {
            ESP_LOGW(TAG, "SNTP time not set within timeout, continuing anyway");
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

// Button task to handle button presses
static void button_task(void *pvParameter)
{
    // Configure button GPIO
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .pull_down_en = 0,
        .pull_up_en = 1,
    };
    gpio_config(&io_conf);

    bool last_button_state = false;
    
    while (1) {
        bool current_button_state = gpio_get_level(BUTTON_GPIO) == 0; // Button pressed when LOW
        
        // Debug: Log button state changes
        if (current_button_state != last_button_state) {
            ESP_LOGI(TAG, "Button state changed: %s", current_button_state ? "PRESSED" : "RELEASED");
        }
        
        if (current_button_state && !last_button_state) {
            ESP_LOGI(TAG, "Button pressed! Fetching random card...");
            
            // Create task to fetch random card
            xTaskCreate(fetch_random_card_task, "fetch_card", 8192, NULL, 5, NULL);
        }
        
        last_button_state = current_button_state;
        vTaskDelay(50 / portTICK_PERIOD_MS); // Debounce delay
    }
}

// Task to fetch random card from Scryfall API
static void fetch_random_card_task(void *pvParameter)
{
    esp_err_t ret = ESP_OK;

    // Configure HTTP client to match the working /sets call
    esp_http_client_config_t config = {
        .url = "https://api.scryfall.com/cards/random",
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .user_agent = "ESP32-MagicCard/1.0",
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .skip_cert_common_name_check = false,
        .host = "api.scryfall.com",
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
    };

    response_accumulator_t acc = {.buffer = NULL, .capacity = 0, .length = 0, .max_capacity = 65536};
    config.user_data = &acc;
    client = esp_http_client_init(&config);

    // Set required headers as per Scryfall API documentation
    esp_http_client_set_header(client, "Accept", "application/json;q=0.9,*/*;q=0.8");
    esp_http_client_set_header(client, "User-Agent", "ESP32-MagicCard/1.0");
    esp_http_client_set_header(client, "Connection", "close");
    esp_http_client_set_header(client, "Host", "api.scryfall.com");

    // Perform request
    ret = esp_http_client_perform(client);

    if (ret == ESP_OK) {
        int status_code = esp_http_client_get_status_code(client);
        int content_length = esp_http_client_get_content_length(client);
        ESP_LOGI(TAG, "[SCRYFALL_RANDOM] HTTPS Status = %d, len=%d", status_code, content_length);

        if (status_code == 200) {
            ESP_LOGI(TAG, "[SCRYFALL_RANDOM] Received %d bytes", acc.length);
            // Parse JSON response and print key fields
            cJSON *json = cJSON_Parse(acc.buffer ? acc.buffer : "");
                if (json) {
                    cJSON *name = cJSON_GetObjectItem(json, "name");
                    cJSON *mana_cost = cJSON_GetObjectItem(json, "mana_cost");
                    cJSON *type_line = cJSON_GetObjectItem(json, "type_line");
                    cJSON *oracle_text = cJSON_GetObjectItem(json, "oracle_text");
                    cJSON *image_uris = cJSON_GetObjectItem(json, "image_uris");

                        if (name && name->valuestring) {
                            printf("\n=== RANDOM MAGIC CARD ===\n");
                            printf("Name: %s\n", name->valuestring);

                            if (mana_cost && mana_cost->valuestring) {
                                printf("Mana Cost: %s\n", mana_cost->valuestring);
                            }

                            if (type_line && type_line->valuestring) {
                                printf("Type: %s\n", type_line->valuestring);
                            }

                            if (oracle_text && oracle_text->valuestring) {
                                printf("Oracle Text:\n%s\n", oracle_text->valuestring);
                            }

                            if (image_uris) {
                                cJSON *normal = cJSON_GetObjectItem(image_uris, "normal");
                                if (normal && normal->valuestring) {
                                    printf("Image URL: %s\n", normal->valuestring);
                                }
                            }

                            printf("========================\n\n");

                            // Build a single string for LVGL label
                            const char *name_str = name->valuestring ? name->valuestring : "";
                            const char *mana_str = (mana_cost && mana_cost->valuestring) ? mana_cost->valuestring : "";
                            const char *type_str = (type_line && type_line->valuestring) ? type_line->valuestring : "";
                            const char *oracle_str = (oracle_text && oracle_text->valuestring) ? oracle_text->valuestring : "";
                            char *ui_text = NULL;
                            size_t needed = strlen(name_str) + strlen(mana_str) + strlen(type_str) + strlen(oracle_str) + 64;
                            ui_text = malloc(needed);
                            if (ui_text) {
                                snprintf(ui_text, needed, "Name: %s\nCost: %s\nType: %s\n\n%s", name_str, mana_str, type_str, oracle_str);
                                ui_post_card_text(ui_text);
                                free(ui_text);
                            }
                        } else {
                        ESP_LOGW(TAG, "[SCRYFALL_RANDOM] JSON does not contain expected fields");
                    }

                cJSON_Delete(json);
            } else {
                ESP_LOGE(TAG, "[SCRYFALL_RANDOM] Failed to parse JSON");
            }
        }
    } else {
        ESP_LOGE(TAG, "[SCRYFALL_RANDOM] HTTPS request failed: %s", esp_err_to_name(ret));
    }

            if (acc.buffer) free(acc.buffer);
    esp_http_client_cleanup(client);
    vTaskDelete(NULL);
}

void app_main(void)
{
    // Initialize NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "ESP32 Magic Card Randomizer");
    ESP_LOGI(TAG, "Press the BOOT button (GPIO0) to get a random Magic card!");

    // Initialize WiFi
    wifi_init_sta();

    // Sync time for TLS certificate validation
    initialize_sntp_and_wait();

    // Initialize LVGL/display and UI queue
    s_ui_queue = xQueueCreate(2, sizeof(char*));
    lvgl_init_display();
    xTaskCreate(ui_task, "ui_task", 6144, NULL, 6, NULL);

    // Create button task
    xTaskCreate(button_task, "button_task", 2048, NULL, 10, NULL);
    
    // Keep main task alive
    while (1) {
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}

// ---------------- LVGL / Display Integration ----------------

static void lv_tick_timer_cb(void *arg)
{
    lv_tick_inc(2);
}

static void lvgl_flush_cb(lv_disp_drv_t *disp_drv, const lv_area_t *area, lv_color_t *color_map)
{
    int x1 = area->x1;
    int y1 = area->y1;
    int x2 = area->x2;
    int y2 = area->y2;
    // ILI9341 expects end coordinates inclusive +1
    esp_lcd_panel_draw_bitmap(s_lcd_panel, x1, y1, x2 + 1, y2 + 1, color_map);
    lv_disp_flush_ready(disp_drv);
}

static bool try_panel_st7789(spi_host_device_t host,
                             int pin_sclk,
                             int pin_mosi,
                             int pin_miso,
                             int pin_cs,
                             int pin_dc,
                             int pin_rst,
                             int pclk_hz)
{
    // Create SPI bus
    spi_bus_config_t buscfg = {
        .mosi_io_num = pin_mosi,
        .miso_io_num = (pin_miso >= 0) ? pin_miso : -1,
        .sclk_io_num = pin_sclk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_HRES * 40 * sizeof(lv_color_t),
        .flags = SPICOMMON_BUSFLAG_MASTER,
    };
    if (spi_bus_initialize(host, &buscfg, SPI_DMA_CH_AUTO) != ESP_OK) {
        return false;
    }
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = pin_dc,
        .cs_gpio_num = pin_cs,
        .pclk_hz = pclk_hz,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    if (esp_lcd_new_panel_io_spi(host, &io_config, &s_lcd_io) != ESP_OK) {
        spi_bus_free(host);
        return false;
    }
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = pin_rst,
        .color_space = ESP_LCD_COLOR_SPACE_RGB,
        .bits_per_pixel = 16,
        .vendor_config = NULL,
    };
    if (esp_lcd_new_panel_st7789(s_lcd_io, &panel_config, &s_lcd_panel) == ESP_OK &&
        esp_lcd_panel_reset(s_lcd_panel) == ESP_OK &&
        esp_lcd_panel_init(s_lcd_panel) == ESP_OK) {
        ESP_LOGI(TAG, "ST7789 OK host=%d sclk=%d mosi=%d cs=%d dc=%d rst=%d clk=%d",
                 host, pin_sclk, pin_mosi, pin_cs, pin_dc, pin_rst, pclk_hz);
        return true;
    }
    if (s_lcd_panel) { esp_lcd_panel_del(s_lcd_panel); s_lcd_panel = NULL; }
    if (s_lcd_io) { esp_lcd_panel_io_del(s_lcd_io); s_lcd_io = NULL; }
    spi_bus_free(host);
    return false;
}

static void lvgl_init_display(void)
{
    // Try a known common mapping first (Sunton/TTGO-style 2.4"/2.8" ILI9341):
    // HSPI(SPI2): SCLK=14, MOSI=13, MISO=12, CS=15, DC=2, RST tied to EN (-1), BL=27
    {
        spi_bus_config_t buscfg = {
            .mosi_io_num = 13,
            .miso_io_num = 12,
            .sclk_io_num = 14,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = LCD_HRES * 40 * sizeof(lv_color_t),
            .flags = SPICOMMON_BUSFLAG_MASTER,
        };
        if (spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO) == ESP_OK) {
            esp_lcd_panel_io_spi_config_t io_config = {
                .dc_gpio_num = 2,
                .cs_gpio_num = 15,
                .pclk_hz = 20000000,
                .lcd_cmd_bits = 8,
                .lcd_param_bits = 8,
                .spi_mode = 0,
                .trans_queue_depth = 10,
            };
            if (esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &s_lcd_io) == ESP_OK) {
                esp_lcd_panel_dev_config_t panel_config = {
                    .reset_gpio_num = -1, // tied to EN on many boards
                    .color_space = ESP_LCD_COLOR_SPACE_RGB,
                    .bits_per_pixel = 16,
                    .vendor_config = NULL,
                };
                if (esp_lcd_new_panel_ili9341(s_lcd_io, &panel_config, &s_lcd_panel) == ESP_OK &&
                    esp_lcd_panel_reset(s_lcd_panel) == ESP_OK &&
                    esp_lcd_panel_init(s_lcd_panel) == ESP_OK) {
                    ESP_LOGI(TAG, "Panel OK (predef) host=%d sclk=%d mosi=%d cs=%d dc=%d rst=%d clk=%d",
                             SPI2_HOST, 14, 13, 15, 2, -1, 20000000);
                } else {
                    if (s_lcd_panel) { esp_lcd_panel_del(s_lcd_panel); s_lcd_panel = NULL; }
                    if (s_lcd_io) { esp_lcd_panel_io_del(s_lcd_io); s_lcd_io = NULL; }
                    spi_bus_free(SPI2_HOST);
                }
            } else {
                spi_bus_free(SPI2_HOST);
            }
        }
        if (s_lcd_panel) {
            // Ensure display is ON and backlight configured
            esp_lcd_panel_disp_on_off(s_lcd_panel, true);
            if (LCD_PIN_BL >= 0) {
                gpio_config_t io_conf = {
                    .intr_type = GPIO_INTR_DISABLE,
                    .mode = GPIO_MODE_OUTPUT,
                    .pin_bit_mask = (1ULL << LCD_PIN_BL),
                    .pull_down_en = 0,
                    .pull_up_en = 0,
                };
                gpio_config(&io_conf);
                gpio_set_level(LCD_PIN_BL, 1);
            }
            goto after_panel_ready;
        }
    }

    // Try common SPI hosts/pins and CS/DC/RST combos with safe clocks
    const struct { spi_host_device_t host; int sclk; int mosi; } spi_candidates[] = {
        { SPI3_HOST, 18, 23 }, // VSPI default
        { SPI2_HOST, 14, 13 }, // HSPI default
    };
    const int cs_candidates[]  = { LCD_PIN_CS, 5, 15 };
    const int dc_candidates[]  = { LCD_PIN_DC, 16, 2 };
    const int rst_candidates[] = { LCD_PIN_RST, 17, 33 };
    const int clk_candidates[] = { 20000000, 10000000, LCD_SPI_CLOCK_HZ };

    bool ok = false;
    for (size_t si = 0; si < sizeof(spi_candidates)/sizeof(spi_candidates[0]) && !ok; ++si) {
        for (size_t ci = 0; ci < sizeof(cs_candidates)/sizeof(cs_candidates[0]) && !ok; ++ci) {
            for (size_t di = 0; di < sizeof(dc_candidates)/sizeof(dc_candidates[0]) && !ok; ++di) {
                for (size_t ri = 0; ri < sizeof(rst_candidates)/sizeof(rst_candidates[0]) && !ok; ++ri) {
                    for (size_t ki = 0; ki < sizeof(clk_candidates)/sizeof(clk_candidates[0]) && !ok; ++ki) {
                        // Init SPI bus
                        spi_bus_config_t buscfg = {
                            .mosi_io_num = spi_candidates[si].mosi,
                            .miso_io_num = (LCD_PIN_MISO >= 0) ? LCD_PIN_MISO : -1,
                            .sclk_io_num = spi_candidates[si].sclk,
                            .quadwp_io_num = -1,
                            .quadhd_io_num = -1,
                            .max_transfer_sz = LCD_HRES * 40 * sizeof(lv_color_t),
                            .flags = SPICOMMON_BUSFLAG_MASTER,
                        };
                        if (spi_bus_initialize(spi_candidates[si].host, &buscfg, SPI_DMA_CH_AUTO) != ESP_OK) {
                            continue;
                        }
                        esp_lcd_panel_io_spi_config_t io_config = {
                            .dc_gpio_num = dc_candidates[di],
                            .cs_gpio_num = cs_candidates[ci],
                            .pclk_hz = clk_candidates[ki],
                            .lcd_cmd_bits = 8,
                            .lcd_param_bits = 8,
                            .spi_mode = 0,
                            .trans_queue_depth = 10,
                        };
                        if (esp_lcd_new_panel_io_spi(spi_candidates[si].host, &io_config, &s_lcd_io) != ESP_OK) {
                            spi_bus_free(spi_candidates[si].host);
                            continue;
                        }
                        esp_lcd_panel_dev_config_t panel_config = {
                            .reset_gpio_num = rst_candidates[ri],
                            .color_space = ESP_LCD_COLOR_SPACE_RGB,
                            .bits_per_pixel = 16,
                            .vendor_config = NULL,
                        };
                        if (esp_lcd_new_panel_ili9341(s_lcd_io, &panel_config, &s_lcd_panel) == ESP_OK &&
                            esp_lcd_panel_reset(s_lcd_panel) == ESP_OK &&
                            esp_lcd_panel_init(s_lcd_panel) == ESP_OK) {
                            ESP_LOGI(TAG, "Panel OK host=%d sclk=%d mosi=%d cs=%d dc=%d rst=%d clk=%d",
                                     spi_candidates[si].host, spi_candidates[si].sclk, spi_candidates[si].mosi,
                                     cs_candidates[ci], dc_candidates[di], rst_candidates[ri], clk_candidates[ki]);
                            ok = true;
                        } else {
                            if (s_lcd_panel) { esp_lcd_panel_del(s_lcd_panel); s_lcd_panel = NULL; }
                            if (s_lcd_io) { esp_lcd_panel_io_del(s_lcd_io); s_lcd_io = NULL; }
                            spi_bus_free(spi_candidates[si].host);
                        }
                    }
                }
            }
        }
    }
    // If ILI9341 attempts failed, try ST7789 combos
    if (!ok) {
        for (size_t si = 0; si < sizeof(spi_candidates)/sizeof(spi_candidates[0]) && !ok; ++si) {
            for (size_t ci = 0; ci < sizeof(cs_candidates)/sizeof(cs_candidates[0]) && !ok; ++ci) {
                for (size_t di = 0; di < sizeof(dc_candidates)/sizeof(dc_candidates[0]) && !ok; ++di) {
                    for (size_t ri = 0; ri < sizeof(rst_candidates)/sizeof(rst_candidates[0]) && !ok; ++ri) {
                        for (size_t ki = 0; ki < sizeof(clk_candidates)/sizeof(clk_candidates[0]) && !ok; ++ki) {
                            if (try_panel_st7789(spi_candidates[si].host,
                                                 spi_candidates[si].sclk,
                                                 spi_candidates[si].mosi,
                                                 LCD_PIN_MISO,
                                                 cs_candidates[ci],
                                                 dc_candidates[di],
                                                 rst_candidates[ri],
                                                 clk_candidates[ki])) {
                                ok = true;
                            }
                        }
                    }
                }
            }
        }
    }
    if (!ok) {
        ESP_LOGE(TAG, "Failed to init panel with common pins (ILI9341/ST7789). Check wiring/controller.");
        return;
    }
after_panel_ready:
    esp_lcd_panel_disp_on_off(s_lcd_panel, true);
    // Set rotation if needed (mirror X/Y or swap axes). Keep default for now.
    // esp_lcd_panel_mirror(s_lcd_panel, false, false);
    // esp_lcd_panel_swap_xy(s_lcd_panel, false);

    // Backlight
    if (LCD_PIN_BL >= 0) {
        gpio_config_t io_conf = {
            .intr_type = GPIO_INTR_DISABLE,
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = (1ULL << LCD_PIN_BL),
            .pull_down_en = 0,
            .pull_up_en = 0,
        };
        gpio_config(&io_conf);
        gpio_set_level(LCD_PIN_BL, 1);
    }

    // Orientation/invert test matrix with color bands
    {
        const size_t band_lines = 40;
        const size_t buf_pixels = LCD_HRES * band_lines;
        lv_color_t *band = (lv_color_t *)heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA);
        if (band) {
            const lv_color_t colors[3] = { lv_color_hex(0xFF0000), lv_color_hex(0x00FF00), lv_color_hex(0x0000FF) };
            const bool swaps[2] = { false, true };
            const bool mirrors[2] = { false, true };
            const bool inverts[2] = { false, true };
            for (int sx = 0; sx < 2; ++sx) {
                for (int mx = 0; mx < 2; ++mx) {
                    for (int my = 0; my < 2; ++my) {
                        for (int inv = 0; inv < 2; ++inv) {
                            esp_lcd_panel_swap_xy(s_lcd_panel, swaps[sx]);
                            esp_lcd_panel_mirror(s_lcd_panel, mirrors[mx], mirrors[my]);
                            esp_lcd_panel_invert_color(s_lcd_panel, inverts[inv]);
                            ESP_LOGI(TAG, "Draw with swap=%d mirrorX=%d mirrorY=%d invert=%d", swaps[sx], mirrors[mx], mirrors[my], inverts[inv]);
                            for (int c = 0; c < 3; ++c) {
                                for (size_t y = 0; y < LCD_VRES; y += band_lines) {
                                    for (size_t i = 0; i < buf_pixels; ++i) band[i] = colors[c];
                                    size_t y2 = y + band_lines;
                                    if (y2 > LCD_VRES) y2 = LCD_VRES;
                                    esp_lcd_panel_draw_bitmap(s_lcd_panel, 0, (int)y, LCD_HRES, (int)y2, band);
                                }
                                vTaskDelay(pdMS_TO_TICKS(200));
                            }
                        }
                    }
                }
            }
            free(band);
        }
    }

    // LVGL init
    lv_init();

    // LVGL draw buffers
    size_t buf_pixels = LCD_HRES * 40; // 40 lines buffer
    lv_color_t *buf1 = (lv_color_t *)heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA);
    lv_color_t *buf2 = (lv_color_t *)heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA);
    lv_disp_draw_buf_init(&s_lvgl_draw_buf, buf1, buf2, buf_pixels);

    // LVGL display driver
    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = LCD_HRES;
    disp_drv.ver_res = LCD_VRES;
    disp_drv.flush_cb = lvgl_flush_cb;
    disp_drv.draw_buf = &s_lvgl_draw_buf;
    s_lvgl_disp = lv_disp_drv_register(&disp_drv);

    // Tick timer (2ms)
    const esp_timer_create_args_t periodic_timer_args = {
        .callback = &lv_tick_timer_cb,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "lv_tick"
    };
    ESP_ERROR_CHECK(esp_timer_create(&periodic_timer_args, &s_lvgl_tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_lvgl_tick_timer, 2000)); // 2ms
}


static void ui_task(void *pv)
{
    // Create simple UI
    s_label = lv_label_create(lv_scr_act());
    lv_obj_set_width(s_label, LCD_HRES - 10);
    lv_label_set_long_mode(s_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_label, LV_ALIGN_TOP_LEFT, 5, 5);
    lv_label_set_text(s_label, "Press BOOT to fetch a random card...");

    for (;;) {
        // Handle LVGL timers
        lv_timer_handler();

        // Receive UI updates
        char *new_text = NULL;
        if (xQueueReceive(s_ui_queue, &new_text, pdMS_TO_TICKS(5)) == pdTRUE) {
            if (new_text) {
                lv_label_set_text(s_label, new_text);
                free(new_text);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void ui_post_card_text(const char *text)
{
    if (!s_ui_queue) return;
    if (!text) return;
    size_t len = strlen(text);
    char *copy = malloc(len + 1);
    if (!copy) return;
    memcpy(copy, text, len + 1);
    xQueueSend(s_ui_queue, &copy, 0);
}

