#include "gateway_access.h"
#include "esp_random.h"
#include "esp_log.h"
#include "nvs.h"
#include <string.h>

static char token[65];
void gateway_access_init(void)
{
    token[0] = 0;
    nvs_handle_t handle;
    esp_err_t err = nvs_open("gateway_access", NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        uint8_t bytes[32];
        size_t len = sizeof(bytes);
        err = nvs_get_blob(handle, "operator", bytes, &len);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            len = sizeof(bytes);
            esp_fill_random(bytes, sizeof(bytes));
            err = nvs_set_blob(handle, "operator", bytes, sizeof(bytes));
            if (err == ESP_OK)
                err = nvs_commit(handle);
        }
        nvs_close(handle);
        if (err == ESP_OK && len == sizeof(bytes)) {
            static const char digits[] = "0123456789abcdef";
            for (size_t i = 0; i < sizeof(bytes); ++i) {
                token[2 * i] = digits[bytes[i] >> 4];
                token[2 * i + 1] = digits[bytes[i] & 15];
            }
            return;
        }
    }
    ESP_LOGE("gateway_access", "Operator key unavailable; remote writes disabled");
}

const char *gateway_physical_token(void)
{
    return token;
}

bool gateway_token_matches(const char *candidate)
{
    if (!token[0] || !candidate || strlen(candidate) != sizeof(token) - 1)
        return false;
    unsigned difference = 0;
    for (size_t i = 0; i < sizeof(token) - 1; ++i)
        difference |= token[i] ^ candidate[i];
    return difference == 0;
}

bool gateway_can_write(httpd_req_t *req)
{
    char header[72];
    return httpd_req_get_hdr_value_len(req, "Authorization") == sizeof(header) - 1 &&
           httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) == ESP_OK &&
           memcmp(header, "Bearer ", 7) == 0 && gateway_token_matches(header + 7);
}

bool gateway_confirms_action(httpd_req_t *req, const char *action)
{
    char confirmed[32];
    return strlen(action) < sizeof(confirmed) &&
           httpd_req_get_hdr_value_len(req, "X-Confirm-Action") == strlen(action) &&
           httpd_req_get_hdr_value_str(req, "X-Confirm-Action", confirmed, sizeof(confirmed)) ==
               ESP_OK &&
           strcmp(confirmed, action) == 0;
}
