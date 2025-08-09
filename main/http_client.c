#include "http_client.h"

#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "display.h"

static const char *TAG = "HTTP";

typedef struct {
    char *buffer;
    int capacity;
    int length;
    int max_capacity;
} response_accumulator_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    switch(evt->event_id) {
        case HTTP_EVENT_ON_DATA: {
            if (evt->user_data && evt->data && evt->data_len > 0) {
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
                    if (acc->length + copy_len + 1 > acc->capacity) copy_len = acc->capacity - acc->length - 1;
                    if (copy_len > 0) {
                        memcpy(acc->buffer + acc->length, evt->data, copy_len);
                        acc->length += copy_len;
                        acc->buffer[acc->length] = '\0';
                    }
                }
            }
            break;
        }
        default:
            break;
    }
    return ESP_OK;
}

void http_fetch_random_card(void)
{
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
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Accept", "application/json;q=0.9,*/*;q=0.8");
    esp_http_client_set_header(client, "User-Agent", "ESP32-MagicCard/1.0");
    esp_http_client_set_header(client, "Connection", "close");
    esp_http_client_set_header(client, "Host", "api.scryfall.com");

    esp_err_t ret = esp_http_client_perform(client);
    if (ret == ESP_OK) {
        int status_code = esp_http_client_get_status_code(client);
        if (status_code == 200) {
            cJSON *json = cJSON_Parse(acc.buffer ? acc.buffer : "");
            if (json) {
                cJSON *name = cJSON_GetObjectItem(json, "name");
                cJSON *mana_cost = cJSON_GetObjectItem(json, "mana_cost");
                cJSON *type_line = cJSON_GetObjectItem(json, "type_line");
                cJSON *oracle_text = cJSON_GetObjectItem(json, "oracle_text");
                const char *name_str = (name && name->valuestring) ? name->valuestring : "";
                const char *mana_str = (mana_cost && mana_cost->valuestring) ? mana_cost->valuestring : "";
                const char *type_str = (type_line && type_line->valuestring) ? type_line->valuestring : "";
                const char *oracle_str = (oracle_text && oracle_text->valuestring) ? oracle_text->valuestring : "";
                size_t needed = strlen(name_str) + strlen(mana_str) + strlen(type_str) + strlen(oracle_str) + 64;
                char *ui_text = malloc(needed);
                if (ui_text) {
                    snprintf(ui_text, needed, "Name: %s\nCost: %s\nType: %s\n\n%s", name_str, mana_str, type_str, oracle_str);
                    display_post_text(ui_text);
                    free(ui_text);
                }
                cJSON_Delete(json);
            }
        }
    }
    if (acc.buffer) free(acc.buffer);
    esp_http_client_cleanup(client);
}

