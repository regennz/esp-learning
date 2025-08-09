# ESP32 SSL/TLS Troubleshooting Guide

## Common SSL/TLS Issues and Solutions

### 1. SSL Handshake Error `-0x7780`

**Symptoms:**
```
E (18166) esp-tls-mbedtls: mbedtls_ssl_handshake returned -0x7780
```

**Possible Causes:**
- **Cipher suite incompatibility** between ESP32 mbedTLS and server
- **Missing SHA-512 support** for ECDSA SHA-384 certificates
- **Hardware acceleration conflicts** with certain cipher suites
- **TLS version mismatch** (server requires TLS 1.3, ESP32 only supports 1.2)

**Solutions:**

#### A. Enable SHA-512 Support
If the server uses ECDSA SHA-384 certificates:
```bash
# In sdkconfig, ensure this is enabled:
CONFIG_MBEDTLS_SHA512_C=y
```

#### B. Disable Hardware MPI Acceleration
```bash
# In sdkconfig, disable hardware acceleration:
# CONFIG_MBEDTLS_HARDWARE_MPI is not set
```

#### C. Use RSA Certificates Instead of ECDSA
For existing devices that can't be updated:
- Generate RSA 2048-bit certificate signing request (CSR)
- Use SHA-256 signature algorithm instead of SHA-384
- This avoids the need for SHA-512 support

### 2. Certificate Verification Issues

**Symptoms:**
```
E (xxxx) esp-tls-mbedtls: No server verification option set in esp_tls_cfg_t structure
```

**Solutions:**
```c
// Proper SSL configuration
esp_http_client_config_t config = {
    .url = "https://api.example.com",
    .crt_bundle_attach = esp_crt_bundle_attach,
    .skip_cert_common_name_check = true,
};
```

### 3. Debugging Methodology

#### Step 1: Create Minimal Test Case
```c
// Minimal HTTPS test
#include "esp_http_client.h"
#include "esp_crt_bundle.h"

static esp_err_t http_event_handler(esp_http_client_event_t *evt) {
    switch(evt->event_id) {
        case HTTP_EVENT_ON_DATA:
            ESP_LOGI(TAG, "Data received: %.*s", evt->data_len, (char*)evt->data);
            break;
        case HTTP_EVENT_ERROR:
            ESP_LOGE(TAG, "HTTP Error: %s", esp_err_to_name(evt->data));
            break;
    }
    return ESP_OK;
}

void test_https() {
    esp_http_client_config_t config = {
        .url = "https://httpbin.org/get",
        .event_handler = http_event_handler,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_err_t err = esp_http_client_perform(client);
    ESP_LOGI(TAG, "HTTP Status: %d, Error: %s", 
             esp_http_client_get_status_code(client), 
             esp_err_to_name(err));
    esp_http_client_cleanup(client);
}
```

#### Step 2: Binary Search Through sdkconfig
1. **Export current config:** `idf.py menuconfig` → Save
2. **Compare with default:** `diff sdkconfig sdkconfig.defaults`
3. **Binary search:** Comment out half the differences, test, repeat
4. **Narrow down:** Focus on mbedTLS-related settings

#### Step 3: Analyze Server Certificate
```bash
# Check certificate signature algorithm
openssl s_client -connect api.example.com:443 -servername api.example.com < /dev/null | openssl x509 -text -noout | grep "Signature Algorithm"
```

### 4. Common Configuration Issues

#### Missing Dependencies
```cmake
# In CMakeLists.txt
idf_component_register(
    SRCS "main.c"
    PRIV_REQUIRES esp_http_client json nvs_flash mbedtls
)
```

#### Incorrect SSL Configuration
```c
// ❌ Wrong - missing certificate verification
esp_http_client_config_t config = {
    .url = "https://api.example.com",
    // Missing crt_bundle_attach
};

// ✅ Correct - with certificate verification
esp_http_client_config_t config = {
    .url = "https://api.example.com",
    .crt_bundle_attach = esp_crt_bundle_attach,
    .skip_cert_common_name_check = true,
};
```

### 5. Testing Different APIs

#### Test with Known Working APIs
```c
// Test with httpbin.org (usually works)
.url = "https://httpbin.org/get"

// Test with JSONPlaceholder
.url = "https://jsonplaceholder.typicode.com/posts/1"

// Test with IP instead of domain
.url = "https://1.1.1.1/"
```

### 6. Environment-Specific Issues

#### Cloudflare CDN
- **Issue:** Cloudflare has strict SSL requirements
- **Solution:** May require specific cipher suites or TLS versions
- **Workaround:** Use different API endpoints or contact API provider

#### Corporate Networks
- **Issue:** Firewall/proxy blocking HTTPS
- **Solution:** Check network policies, use HTTP if allowed

### 7. Useful Commands

#### Check SSL Configuration
```bash
# View current mbedTLS settings
grep "CONFIG_MBEDTLS" sdkconfig

# Check certificate bundle
grep "CONFIG_MBEDTLS_CERTIFICATE_BUNDLE" sdkconfig
```

#### Monitor SSL Handshake
```bash
# Enable SSL debugging
export ESP_LOG_LEVEL=DEBUG
idf.py monitor
```

### 8. Example Working Configuration

```c
// Working HTTPS configuration for most APIs
esp_http_client_config_t config = {
    .url = "https://api.example.com",
    .method = HTTP_METHOD_GET,
    .event_handler = http_event_handler,
    .user_agent = "ESP32/1.0",
    .timeout_ms = 10000,
    .crt_bundle_attach = esp_crt_bundle_attach,
    .skip_cert_common_name_check = true,
    .transport_type = HTTP_TRANSPORT_OVER_SSL,
    .buffer_size = 1024,
    .buffer_size_tx = 1024,
};
```

## References

- [ESP-IDF HTTP Client Documentation](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/protocols/esp_http_client.html)
- [mbedTLS Configuration Guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/protocols/esp_http_client.html)
- [Scryfall API Documentation](https://scryfall.com/docs/api) 