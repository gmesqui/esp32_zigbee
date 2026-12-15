#include "gateway_access.h"
#include "esp_random.h"
#include "esp_log.h"
#include "mbedtls/md.h"
#include "mbedtls/pkcs5.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>

#define ACCESS_NS "gateway_access"
#define SESSION_COOKIE "zigbee_session="
#define SESSION_BYTES 32
#define PASSWORD_MIN 8
#define PASSWORD_MAX 63

static uint8_t password_salt[16];
static uint8_t password_hash[32];
static bool password_ready;
static bool password_setup_allowed;
static char session_id[SESSION_BYTES * 2 + 1];
static char session_cookie[128];

static bool load_password(void)
{
    nvs_handle_t handle;
    password_setup_allowed = false;
    esp_err_t open_err = nvs_open(ACCESS_NS, NVS_READONLY, &handle);
    if (open_err == ESP_ERR_NVS_NOT_FOUND) {
        password_setup_allowed = true;
        return false;
    }
    if (open_err != ESP_OK) return false;
    size_t salt_len = sizeof(password_salt), hash_len = sizeof(password_hash);
    esp_err_t salt_err = nvs_get_blob(handle, "panel_salt", password_salt, &salt_len);
    esp_err_t hash_err = nvs_get_blob(handle, "panel_hash", password_hash, &hash_len);
    nvs_close(handle);
    if (salt_err == ESP_ERR_NVS_NOT_FOUND && hash_err == ESP_ERR_NVS_NOT_FOUND) {
        password_setup_allowed = true;
        return false;
    }
    return salt_err == ESP_OK && hash_err == ESP_OK &&
           salt_len == sizeof(password_salt) && hash_len == sizeof(password_hash);
}

void gateway_access_init(void)
{
    password_ready = load_password();
    session_id[0] = 0;
    if (!password_ready)
        ESP_LOGI("gateway_access", "Panel password setup required on first visit");
}

bool gateway_password_configured(void) { return password_ready; }
bool gateway_password_setup_allowed(void) { return password_setup_allowed; }

static bool hash_password(const char *password, uint8_t out[32])
{
    size_t len = strlen(password);
    if (len < PASSWORD_MIN || len > PASSWORD_MAX) return false;
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,
        (const unsigned char *)password, len, password_salt, sizeof(password_salt),
        30000, 32, out) == 0;
}

bool gateway_password_set(const char *password)
{
    if (password_ready || !password_setup_allowed || !password) return false;
    size_t len = strlen(password);
    if (len < PASSWORD_MIN || len > PASSWORD_MAX) return false;
    esp_fill_random(password_salt, sizeof(password_salt));
    uint8_t hash[32];
    if (!hash_password(password, hash)) return false;
    nvs_handle_t handle;
    if (nvs_open(ACCESS_NS, NVS_READWRITE, &handle) != ESP_OK) return false;
    esp_err_t err = nvs_set_blob(handle, "panel_salt", password_salt, sizeof(password_salt));
    if (err == ESP_OK) err = nvs_set_blob(handle, "panel_hash", hash, sizeof(hash));
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    memset(hash, 0, sizeof(hash));
    if (err != ESP_OK) return false;
    password_ready = load_password();
    return password_ready;
}

bool gateway_password_matches(const char *password)
{
    if (!password_ready || !password) return false;
    uint8_t candidate[32];
    if (!hash_password(password, candidate)) return false;
    uint8_t difference = 0;
    for (size_t i = 0; i < sizeof(candidate); ++i) difference |= candidate[i] ^ password_hash[i];
    memset(candidate, 0, sizeof(candidate));
    return difference == 0;
}

void gateway_session_start(httpd_req_t *req)
{
    static const char digits[] = "0123456789abcdef";
    uint8_t bytes[SESSION_BYTES];
    esp_fill_random(bytes, sizeof(bytes));
    for (size_t i = 0; i < sizeof(bytes); ++i) {
        session_id[2 * i] = digits[bytes[i] >> 4];
        session_id[2 * i + 1] = digits[bytes[i] & 15];
    }
    session_id[sizeof(session_id) - 1] = 0;
    snprintf(session_cookie, sizeof(session_cookie),
             "zigbee_session=%s; Path=/; HttpOnly; SameSite=Strict", session_id);
    httpd_resp_set_hdr(req, "Set-Cookie", session_cookie);
}

void gateway_session_end(httpd_req_t *req)
{
    session_id[0] = 0;
    httpd_resp_set_hdr(req, "Set-Cookie", "zigbee_session=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
}

bool gateway_panel_authorized(httpd_req_t *req)
{
    if (!password_ready || !session_id[0]) return false;
    size_t len = httpd_req_get_hdr_value_len(req, "Cookie");
    if (!len || len > 512) return false;
    char cookie[513];
    if (httpd_req_get_hdr_value_str(req, "Cookie", cookie, sizeof(cookie)) != ESP_OK) return false;
    const char *found = strstr(cookie, SESSION_COOKIE);
    if (!found || (found != cookie && found[-1] != ' ' && found[-1] != ';')) return false;
    found += sizeof(SESSION_COOKIE) - 1;
    if (strcspn(found, ";") != sizeof(session_id) - 1) return false;
    unsigned difference = 0;
    for (size_t i = 0; i < sizeof(session_id) - 1; ++i) difference |= found[i] ^ session_id[i];
    return difference == 0;
}

bool gateway_can_write(httpd_req_t *req) { return gateway_panel_authorized(req); }

bool gateway_confirms_action(httpd_req_t *req, const char *action)
{
    char confirmed[32];
    return strlen(action) < sizeof(confirmed) &&
           httpd_req_get_hdr_value_len(req, "X-Confirm-Action") == strlen(action) &&
           httpd_req_get_hdr_value_str(req, "X-Confirm-Action", confirmed, sizeof(confirmed)) == ESP_OK &&
           strcmp(confirmed, action) == 0;
}
