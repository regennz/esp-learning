# ESP32 Magic Card Randomizer - Development Rules

## Project Overview
This ESP32 application fetches random Magic: The Gathering cards from the Scryfall API when a button is pressed. The project includes secure WiFi configuration, proper HTTP client setup, and JSON parsing.

## Code Structure Rules

### 1. WiFi Configuration Security
- **ALWAYS** use separate `wifi_config.h` file for credentials
- **NEVER** commit WiFi credentials to git
- **ALWAYS** include `main/wifi_config.h` in `.gitignore`
- **ALWAYS** provide `wifi_config.h.template` for new developers

```c
// ✅ CORRECT: External config file
#include "wifi_config.h"

// ❌ WRONG: Hardcoded credentials in main file
#define WIFI_SSID "MyWiFi"
#define WIFI_PASS "MyPassword"
```

### 2. HTTP Client Configuration
- **ALWAYS** set both `User-Agent` and `Accept` headers for Scryfall API
- **ALWAYS** use HTTPS for API requests
- **ALWAYS** include proper SSL/TLS configuration
- **ALWAYS** handle connection errors gracefully

```c
// ✅ CORRECT: Proper HTTP client setup
esp_http_client_config_t config = {
    .url = "https://api.scryfall.com/cards/random",
    .method = HTTP_METHOD_GET,
    .event_handler = http_event_handler,
    .user_agent = "ESP32-MagicCard/1.0",
    .timeout_ms = 20000,
    .crt_bundle_attach = esp_crt_bundle_attach,
    .skip_cert_common_name_check = true,
    .skip_cert_verify = true,  // For development/testing
};

// Set required headers
esp_http_client_set_header(client, "Accept", "application/json");
esp_http_client_set_header(client, "User-Agent", "ESP32-MagicCard/1.0");
```

### 3. Button Interface
- **ALWAYS** use GPIO0 (BOOT button) for ESP32 dev boards
- **ALWAYS** include debounce logic
- **ALWAYS** add debug logging for button state changes
- **ALWAYS** use pull-up resistor configuration

```c
// ✅ CORRECT: Button configuration
#define BUTTON_GPIO    GPIO_NUM_0  // BOOT button

gpio_config_t io_conf = {
    .intr_type = GPIO_INTR_DISABLE,
    .mode = GPIO_MODE_INPUT,
    .pin_bit_mask = (1ULL << BUTTON_GPIO),
    .pull_down_en = 0,
    .pull_up_en = 1,
};

// Include debug logging
if (current_button_state != last_button_state) {
    ESP_LOGI(TAG, "Button state changed: %s", 
             current_button_state ? "PRESSED" : "RELEASED");
}
```

### 4. JSON Parsing
- **ALWAYS** check for NULL pointers before accessing JSON values
- **ALWAYS** free JSON objects after use
- **ALWAYS** handle parsing errors gracefully
- **ALWAYS** validate required fields exist

```c
// ✅ CORRECT: Safe JSON parsing
cJSON *json = cJSON_Parse(buffer);
if (json) {
    cJSON *name = cJSON_GetObjectItem(json, "name");
    if (name && name->valuestring) {
        printf("Name: %s\n", name->valuestring);
    }
    cJSON_Delete(json);  // Always free
}
```

### 5. Memory Management
- **ALWAYS** free allocated memory
- **ALWAYS** check malloc return values
- **ALWAYS** use appropriate buffer sizes
- **ALWAYS** handle memory allocation failures

```c
// ✅ CORRECT: Safe memory management
char *buffer = malloc(content_length + 1);
if (buffer) {
    // Use buffer
    free(buffer);  // Always free
} else {
    ESP_LOGE(TAG, "Failed to allocate memory");
}
```

### 6. Error Handling
- **ALWAYS** check return values from ESP-IDF functions
- **ALWAYS** log errors with appropriate log levels
- **ALWAYS** handle network failures gracefully
- **ALWAYS** provide meaningful error messages

```c
// ✅ CORRECT: Proper error handling
esp_err_t ret = esp_http_client_perform(client);
if (ret == ESP_OK) {
    int status_code = esp_http_client_get_status_code(client);
    if (status_code == 200) {
        // Handle success
    } else {
        ESP_LOGE(TAG, "HTTP request failed with status %d", status_code);
    }
} else {
    ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(ret));
}
```

### 7. Task Management
- **ALWAYS** use appropriate stack sizes for tasks
- **ALWAYS** set proper task priorities
- **ALWAYS** handle task creation failures
- **ALWAYS** use FreeRTOS task management properly

```c
// ✅ CORRECT: Task creation
xTaskCreate(fetch_random_card_task, "fetch_card", 8192, NULL, 5, NULL);
```

### 8. Logging Standards
- **ALWAYS** use appropriate log levels (ERROR, WARN, INFO, DEBUG)
- **ALWAYS** include meaningful log messages
- **ALWAYS** use consistent log formatting
- **ALWAYS** include relevant data in logs

```c
// ✅ CORRECT: Good logging
ESP_LOGI(TAG, "Button pressed! Fetching random card...");
ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(ret));
ESP_LOGI(TAG, "HTTP Status = %d, content_length = %d", status_code, content_length);
```

## Build and Deployment Rules

### 1. Build Process
- **ALWAYS** run `idf.py build` before flashing
- **ALWAYS** check for build errors
- **ALWAYS** verify WiFi credentials before building
- **ALWAYS** use correct target chip

### 2. Flashing Process
- **ALWAYS** use correct serial port
- **ALWAYS** verify device connection before flashing
- **ALWAYS** monitor output after flashing
- **ALWAYS** test functionality after deployment

### 3. Development Workflow
- **ALWAYS** terminate any previous serial monitor session before building/flashing
  - If a monitor is running, stop it first to free the serial port
  - Never start a new build/flash while a monitor holds the port
- **ALWAYS** use version control for code changes
- **ALWAYS** test on actual hardware
- **ALWAYS** document configuration changes

## Security Rules

### 1. Credential Management
- **NEVER** commit sensitive data to git
- **ALWAYS** use environment variables or separate config files
- **ALWAYS** provide templates for configuration
- **ALWAYS** document security practices

### 2. Network Security
- **ALWAYS** use HTTPS for API requests
- **ALWAYS** validate SSL certificates in production
- **ALWAYS** handle network timeouts
- **ALWAYS** implement proper error handling

## Testing Rules

### 1. Hardware Testing
- **ALWAYS** test button functionality
- **ALWAYS** verify WiFi connectivity
- **ALWAYS** test API responses
- **ALWAYS** check memory usage

### 2. Debugging
- **ALWAYS** include debug output for troubleshooting
- **ALWAYS** use serial monitor for debugging
- **ALWAYS** log important state changes
- **ALWAYS** provide clear error messages

## Documentation Rules

### 1. Code Comments
- **ALWAYS** comment complex logic
- **ALWAYS** explain configuration choices
- **ALWAYS** document API requirements
- **ALWAYS** include usage examples

### 2. README Updates
- **ALWAYS** update README when configuration changes
- **ALWAYS** document setup requirements
- **ALWAYS** include troubleshooting steps
- **ALWAYS** provide clear installation instructions

## Recent Changes Summary

### ✅ Implemented Improvements:
1. **Secure WiFi Configuration** - External config file with gitignore
2. **Proper HTTP Headers** - User-Agent and Accept headers for Scryfall API
3. **SSL/TLS Configuration** - Certificate verification settings
4. **Button Debug Logging** - State change detection and logging
5. **Error Handling** - Comprehensive error checking and logging
6. **Memory Management** - Proper allocation and deallocation
7. **JSON Parsing Safety** - Null pointer checks and cleanup

### 🔧 Current Issues Being Addressed:
1. **SSL Connection Issues** - Added `skip_cert_verify` for development
2. **Button Detection** - Added debug logging for troubleshooting
3. **API Response Handling** - Improved error handling and logging

### 📋 Next Steps:
1. Test SSL configuration changes
2. Verify API connectivity
3. Test button functionality
4. Validate JSON parsing
5. Optimize memory usage
6. Add production-ready certificate handling 

## Troubleshooting Notes (Root Causes and Fixes)

### HTTPS/TLS Reliability
- Ensure device time is synchronized before any TLS handshake
  - Initialize SNTP and wait until time is set (e.g., `tm_year >= 2016`) to avoid handshake failures
- Provide SNI and enforce SSL explicitly
  - Set `.host = "api.scryfall.com"` and `.transport_type = HTTP_TRANSPORT_OVER_SSL`
  - Keep certificate verification enabled (`.skip_cert_common_name_check = false`) and attach the CRT bundle

### Required HTTP Headers for Scryfall
- Always set both headers explicitly for every request
  - `User-Agent: ESP32-MagicCard/1.0` (or current app/version)
  - `Accept: application/json;q=0.9,*/*;q=0.8`
- Add `Connection: close` and explicit `Host: api.scryfall.com` to avoid connection reuse quirks

### Handling Chunked/Unknown-Length Responses
- Do NOT assume `Content-Length`. Scryfall often uses chunked transfer (length = -1)
- Avoid allocating `content_length` in `HTTP_EVENT_ON_DATA`
- Use a bounded accumulator pattern:
  - Accumulate bytes in `HTTP_EVENT_ON_DATA` via a growable buffer with a strict maximum (e.g., 64 KiB)
  - Or, if not using the event handler, implement a loop calling `esp_http_client_read()` until 0 is returned
  - Null-terminate the buffer and then parse JSON

### Diagnostics and Minimal Repro
- Keep a known-good HTTPS endpoint for sanity checks (e.g., `https://clients3.google.com/generate_204`)
- Prefer a simple HTTP endpoint (e.g., `http://jsonplaceholder.typicode.com/todos/1`) for baseline TCP/DNS testing
- Optional network diagnostics: log IP/DNS, resolve hostnames, and attempt raw TCP connects to gateway and targets

### What Went Wrong Previously
- TLS handshakes failed intermittently because device time wasn’t synced
- Scryfall responses were chunked; the code attempted to `malloc(Content-Length)` and read once, causing OOM/empty payloads
- Missing/implicit headers led to unreliable behavior; explicit `User-Agent`, `Accept`, `Host`, and `Connection: close` stabilized requests
