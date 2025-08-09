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
#include "esp_crt_bundle.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include <time.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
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

// Function declarations
static void event_handler(void* arg, esp_event_base_t event_base,
                         int32_t event_id, void* event_data);
static void wifi_init_sta(void);
static void initialize_sntp_and_wait(void);
static void button_task(void *pvParameter);
static void fetch_random_card_task(void *pvParameter);
static esp_err_t http_event_handler(esp_http_client_event_t *evt);
static void fetch_test_get_task(void *pvParameter);
static void fetch_plain_http_task(void *pvParameter);
static void network_diag_task(void *pvParameter);
static void fetch_google_https_task(void *pvParameter);
static void fetch_example_https_task(void *pvParameter);
static void fetch_scryfall_sets_task(void *pvParameter);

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
    
    // Run network diagnostics first
    xTaskCreate(network_diag_task, "net_diag", 4096, NULL, 6, NULL);

    // Plain HTTP sanity check (no TLS) to verify DNS/TCP/connectivity
    xTaskCreate(fetch_plain_http_task, "fetch_plain", 4096, NULL, 5, NULL);

    // Spawn a simple GET against a public endpoint to verify HTTPS/GET independently of Scryfall
    // Endpoint: https://jsonplaceholder.typicode.com/todos/1
    xTaskCreate(fetch_test_get_task, "fetch_test", 4096, NULL, 5, NULL);

    // Google HTTPS minimal endpoint to validate TLS
    xTaskCreate(fetch_google_https_task, "fetch_google", 4096, NULL, 5, NULL);

    // Example.com HTTPS to validate DigiCert-rooted TLS
    xTaskCreate(fetch_example_https_task, "fetch_example", 4096, NULL, 5, NULL);

    // Scryfall HTTPS test to a simpler endpoint (sets) — disabled
    // xTaskCreate(fetch_scryfall_sets_task, "fetch_scry_sets", 4096, NULL, 5, NULL);
    
    // Create button task
    xTaskCreate(button_task, "button_task", 2048, NULL, 10, NULL);
    
    // Keep main task alive
    while (1) {
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}

// HTTPS test against example.com (DigiCert chain)
static void fetch_example_https_task(void *pvParameter)
{
    esp_err_t ret = ESP_OK;

    esp_http_client_config_t config = {
        .url = "https://example.com/",
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .user_agent = "ESP32-MagicCard/1.0",
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .skip_cert_common_name_check = true,
    };

    esp_http_client_handle_t client_e = esp_http_client_init(&config);
    esp_http_client_set_header(client_e, "Accept", "*/*");
    esp_http_client_set_header(client_e, "Connection", "close");

    ret = esp_http_client_perform(client_e);
    if (ret == ESP_OK) {
        int status_code = esp_http_client_get_status_code(client_e);
        int content_length = esp_http_client_get_content_length(client_e);
        ESP_LOGI(TAG, "[EXAMPLE] HTTPS Status = %d, content_length = %d", status_code, content_length);
    } else {
        ESP_LOGE(TAG, "[EXAMPLE] HTTPS request failed: %s", esp_err_to_name(ret));
    }

    esp_http_client_cleanup(client_e);
    vTaskDelete(NULL);
}

// HTTPS test against Google's captive portal endpoint (returns 204 No Content)
static void fetch_google_https_task(void *pvParameter)
{
    esp_err_t ret = ESP_OK;

    esp_http_client_config_t config = {
        .url = "https://clients3.google.com/generate_204",
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .user_agent = "ESP32-MagicCard/1.0",
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .skip_cert_common_name_check = true,
    };

    esp_http_client_handle_t client_g = esp_http_client_init(&config);
    esp_http_client_set_header(client_g, "Accept", "*/*");
    esp_http_client_set_header(client_g, "Connection", "close");
    esp_http_client_set_header(client_g, "User-Agent", "ESP32-MagicCard/1.0");

    ret = esp_http_client_perform(client_g);
    if (ret == ESP_OK) {
        int status_code = esp_http_client_get_status_code(client_g);
        ESP_LOGI(TAG, "[GOOGLE] HTTPS Status = %d", status_code);
    } else {
        ESP_LOGE(TAG, "[GOOGLE] HTTPS request failed: %s", esp_err_to_name(ret));
    }

    esp_http_client_cleanup(client_g);
    vTaskDelete(NULL);
}

static void log_ip_and_dns(void)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif) {
        esp_netif_ip_info_t ip_info;
        if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
            ESP_LOGI(TAG, "[DIAG] IP: " IPSTR ", GW: " IPSTR ", MASK: " IPSTR,
                     IP2STR(&ip_info.ip), IP2STR(&ip_info.gw), IP2STR(&ip_info.netmask));
        }
        esp_netif_dns_info_t dns;
        if (esp_netif_get_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK) {
            ESP_LOGI(TAG, "[DIAG] DNS(main): " IPSTR, IP2STR(&dns.ip.u_addr.ip4));
        }
        if (esp_netif_get_dns_info(netif, ESP_NETIF_DNS_BACKUP, &dns) == ESP_OK) {
            ESP_LOGI(TAG, "[DIAG] DNS(backup): " IPSTR, IP2STR(&dns.ip.u_addr.ip4));
        }
    }
}

static int resolve_host_ipv4(const char *host, char out_ip[INET_ADDRSTRLEN])
{
    struct addrinfo hints = {0};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    int err = getaddrinfo(host, NULL, &hints, &res);
    if (err != 0 || res == NULL) {
        ESP_LOGE(TAG, "[DIAG] getaddrinfo(%s) failed: %d", host, err);
        return -1;
    }
    struct sockaddr_in *addr = (struct sockaddr_in *)res->ai_addr;
    inet_ntop(AF_INET, &addr->sin_addr, out_ip, INET_ADDRSTRLEN);
    freeaddrinfo(res);
    return 0;
}

static int try_tcp_connect_ipv4(const char *ip, uint16_t port, int timeout_ms)
{
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        ESP_LOGE(TAG, "[DIAG] socket() failed");
        return -1;
    }
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, ip, &addr.sin_addr);

    // Set non-blocking connect with select timeout
    struct timeval tv = { .tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000 };
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    int res = connect(sockfd, (struct sockaddr *)&addr, sizeof(addr));
    if (res < 0) {
        ESP_LOGE(TAG, "[DIAG] connect(%s:%u) failed", ip, (unsigned)port);
        close(sockfd);
        return -1;
    }
    ESP_LOGI(TAG, "[DIAG] connect(%s:%u) OK", ip, (unsigned)port);
    close(sockfd);
    return 0;
}

static void network_diag_task(void *pvParameter)
{
    log_ip_and_dns();

    // Try resolving common hosts
    char ipbuf[INET_ADDRSTRLEN];
    if (resolve_host_ipv4("api.scryfall.com", ipbuf) == 0) {
        ESP_LOGI(TAG, "[DIAG] api.scryfall.com -> %s", ipbuf);
        try_tcp_connect_ipv4(ipbuf, 443, 5000);
    }
    if (resolve_host_ipv4("neverssl.com", ipbuf) == 0) {
        ESP_LOGI(TAG, "[DIAG] neverssl.com -> %s", ipbuf);
        try_tcp_connect_ipv4(ipbuf, 80, 5000);
    }
    if (resolve_host_ipv4("jsonplaceholder.typicode.com", ipbuf) == 0) {
        ESP_LOGI(TAG, "[DIAG] jsonplaceholder.typicode.com -> %s", ipbuf);
        try_tcp_connect_ipv4(ipbuf, 80, 5000);
        try_tcp_connect_ipv4(ipbuf, 443, 5000);
    }

    // Try gateway connect on port 80
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif) {
        esp_netif_ip_info_t ip_info;
        if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
            char gw[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &ip_info.gw, gw, sizeof(gw));
            ESP_LOGI(TAG, "[DIAG] Gateway: %s", gw);
            try_tcp_connect_ipv4(gw, 80, 3000);
        }
    }

    vTaskDelete(NULL);
}

// Scryfall HTTPS test against /sets
static void fetch_scryfall_sets_task(void *pvParameter)
{
    esp_err_t ret = ESP_OK;

    esp_http_client_config_t config = {
        .url = "https://api.scryfall.com/sets",
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .user_agent = "ESP32-MagicCard/1.0",
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .skip_cert_common_name_check = false,
        .host = "api.scryfall.com",
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
    };

    esp_http_client_handle_t h = esp_http_client_init(&config);
    esp_http_client_set_header(h, "Accept", "application/json;q=0.9,*/*;q=0.8");
    esp_http_client_set_header(h, "User-Agent", "ESP32-MagicCard/1.0");
    esp_http_client_set_header(h, "Connection", "close");
    esp_http_client_set_header(h, "Host", "api.scryfall.com");

    ret = esp_http_client_perform(h);
    if (ret == ESP_OK) {
        int status = esp_http_client_get_status_code(h);
        int len = esp_http_client_get_content_length(h);
        ESP_LOGI(TAG, "[SCRYFALL_SETS] HTTPS Status = %d, len=%d", status, len);
    } else {
        ESP_LOGE(TAG, "[SCRYFALL_SETS] HTTPS request failed: %s", esp_err_to_name(ret));
    }

    esp_http_client_cleanup(h);
    vTaskDelete(NULL);
}

// Minimal plain HTTP GET to verify network path without TLS
static void fetch_plain_http_task(void *pvParameter)
{
    esp_err_t ret = ESP_OK;

    esp_http_client_config_t config = {
        .url = "http://jsonplaceholder.typicode.com/todos/1",
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .user_agent = "ESP32-MagicCard/1.0",
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t http = esp_http_client_init(&config);
    esp_http_client_set_header(http, "Accept", "application/json");
    esp_http_client_set_header(http, "User-Agent", "ESP32-MagicCard/1.0");

    ret = esp_http_client_perform(http);
    if (ret == ESP_OK) {
        int status_code = esp_http_client_get_status_code(http);
        int content_length = esp_http_client_get_content_length(http);
        ESP_LOGI(TAG, "[PLAIN] HTTP Status = %d, content_length = %d", status_code, content_length);
        if (status_code == 200 && content_length > 0) {
            char *buf = (char *)malloc(content_length + 1);
            if (buf) {
                int n = esp_http_client_read(http, buf, content_length);
                if (n >= 0) {
                    buf[n] = '\0';
                    ESP_LOGI(TAG, "[PLAIN] Body: %s", buf);
                }
                free(buf);
            }
        }
    } else {
        ESP_LOGE(TAG, "[PLAIN] HTTP request failed: %s", esp_err_to_name(ret));
    }

    esp_http_client_cleanup(http);
    vTaskDelete(NULL);
}

// Simple GET request to a public test endpoint (JSONPlaceholder)
// Useful to verify DNS, TLS and HTTP GET path
static void fetch_test_get_task(void *pvParameter)
{
    esp_err_t ret = ESP_OK;

    esp_http_client_config_t config = {
        .url = "https://jsonplaceholder.typicode.com/todos/1",
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .user_agent = "ESP32-MagicCard/1.0",
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .skip_cert_common_name_check = true,
    };

    esp_http_client_handle_t test_client = esp_http_client_init(&config);
    esp_http_client_set_header(test_client, "Accept", "application/json");
    esp_http_client_set_header(test_client, "User-Agent", "ESP32-MagicCard/1.0");

    ret = esp_http_client_perform(test_client);
    if (ret == ESP_OK) {
        int status_code = esp_http_client_get_status_code(test_client);
        int content_length = esp_http_client_get_content_length(test_client);
        ESP_LOGI(TAG, "[TEST] HTTP Status = %d, content_length = %d", status_code, content_length);

        if (status_code == 200 && content_length > 0) {
            char *buffer = (char *)malloc(content_length + 1);
            if (buffer != NULL) {
                int read_len = esp_http_client_read(test_client, buffer, content_length);
                if (read_len >= 0) {
                    buffer[read_len] = '\0';
                    ESP_LOGI(TAG, "[TEST] Response: %s", buffer);

                    // Minimal parse to validate JSON
                    cJSON *json = cJSON_Parse(buffer);
                    if (json) {
                        cJSON *title = cJSON_GetObjectItem(json, "title");
                        cJSON *completed = cJSON_GetObjectItem(json, "completed");
                        if (title && title->valuestring) {
                            ESP_LOGI(TAG, "[TEST] title: %s", title->valuestring);
                        }
                        if (completed) {
                            ESP_LOGI(TAG, "[TEST] completed: %s", cJSON_IsTrue(completed) ? "true" : "false");
                        }
                        cJSON_Delete(json);
                    }
                }
                free(buffer);
            } else {
                ESP_LOGE(TAG, "[TEST] Failed to allocate buffer of size %d", content_length + 1);
            }
        }
    } else {
        ESP_LOGE(TAG, "[TEST] HTTP request failed: %s", esp_err_to_name(ret));
    }

    esp_http_client_cleanup(test_client);
    vTaskDelete(NULL);
}
