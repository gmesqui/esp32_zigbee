#include "coordinator_ota.h"
#include "device_manager.h"
#include "lwip/sockets.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_zigbee_core.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "nvs_cache.h"
#include "zigbee_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "Coordinator OTA requires bootloader application rollback"
#endif

#define NETWORK_RESTORED BIT0
#define SERVER_READY BIT1
#define SHA_BYTES 32
#define BLOCK_SIZE 4096
static const char *TAG = "coordinator_ota";
static EventGroupHandle_t health;
// Set once before starting either the network server or the Zigbee stack.
static bool trial;
static char boot_id[17];
static portMUX_TYPE transfer_lock = portMUX_INITIALIZER_UNLOCKED;
static bool transfer_busy;

static bool claim_transfer(void)
{
    portENTER_CRITICAL(&transfer_lock);
    bool available = !transfer_busy;
    if (available) transfer_busy = true;
    portEXIT_CRITICAL(&transfer_lock);
    return available;
}

static bool transfer_in_progress(void)
{
    portENTER_CRITICAL(&transfer_lock);
    bool busy = transfer_busy;
    portEXIT_CRITICAL(&transfer_lock);
    return busy;
}

static void release_transfer(void)
{
    portENTER_CRITICAL(&transfer_lock);
    transfer_busy = false;
    portEXIT_CRITICAL(&transfer_lock);
}

typedef struct {
    uint8_t extended_pan[8];
    uint16_t pan;
    uint8_t channel;
    uint8_t count;
    uint64_t devices[MAX_DEVICES];
} network_id_t;

static network_id_t network_id(void)
{
    network_id_t id = { .pan = esp_zb_get_pan_id(), .channel = esp_zb_get_current_channel() };
    esp_zb_get_extended_pan_id(id.extended_pan);
    for (uint8_t i = 0; i < MAX_DEVICES; i++) {
        const device_record_t *dev = dm_get_by_index(i);
        if (dev) id.devices[id.count++] = dev->ieee_addr;
    }
    return id;
}

bool coordinator_ota_trial_boot(void)
{
    return trial;
}

bool coordinator_ota_network_matches(void)
{
    if (!trial) return true;
    network_id_t expected;
    size_t len = sizeof(expected);
    nvs_handle_t db;
    if (nvs_open("fw_ota", NVS_READONLY, &db) != ESP_OK) return false;
    esp_err_t err = nvs_get_blob(db, "network", &expected, &len);
    nvs_close(db);
    uint8_t current_pan[8];
    esp_zb_get_extended_pan_id(current_pan);
    if (err != ESP_OK || len != sizeof(expected) || expected.count > MAX_DEVICES ||
        expected.pan != esp_zb_get_pan_id() || expected.channel != esp_zb_get_current_channel() ||
        memcmp(expected.extended_pan, current_pan, sizeof(current_pan)) != 0) return false;
    for (uint8_t i = 0; i < expected.count; i++) {
        if (!dm_find_by_ieee(expected.devices[i])) return false;
    }
    xEventGroupSetBits(health, NETWORK_RESTORED);
    return true;
}

static void check_boot(void *arg)
{
    const EventBits_t required = NETWORK_RESTORED | SERVER_READY;
    EventBits_t bits = xEventGroupWaitBits(health, required, pdFALSE, pdTRUE,
                                           pdMS_TO_TICKS(120000));
    if ((bits & required) == required && esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        ESP_LOGI(TAG, "OTA confirmed: original Zigbee network and Ethernet services ready");
    } else {
        ESP_LOGE(TAG, "OTA health check failed, rolling back");
        ESP_ERROR_CHECK(esp_ota_mark_app_invalid_rollback_and_reboot());
    }
    vTaskDelete(NULL);
}

void coordinator_ota_init(void)
{
    uint8_t boot_random[8];
    esp_fill_random(boot_random, sizeof(boot_random));
    for (size_t i = 0; i < sizeof(boot_random); i++) {
        snprintf(boot_id + i * 2, 3, "%02x", boot_random[i]);
    }
    esp_ota_img_states_t state;
    ESP_ERROR_CHECK(esp_ota_get_state_partition(esp_ota_get_running_partition(), &state));
    trial = state == ESP_OTA_IMG_PENDING_VERIFY;
    if (trial) {
        health = xEventGroupCreate();
        ESP_ERROR_CHECK(health ? ESP_OK : ESP_ERR_NO_MEM);
        ESP_ERROR_CHECK(xTaskCreate(check_boot, "ota_health", 4096, NULL, 4, NULL)
                        == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    }
}

static esp_err_t reject(httpd_req_t *req, const char *status, const char *message)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_sendstr(req, message);
    return ESP_FAIL; // Close even if an unread request body remains.
}

static esp_err_t send_info(httpd_req_t *req)
{
    char elf[65], json[480];
    const esp_app_desc_t *app = esp_app_get_description();
    for (size_t i = 0; i < SHA_BYTES; i++) {
        snprintf(elf + 2*i, 3, "%02x", app->app_elf_sha256[i]);
    }
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    bool valid = esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_VALID;
    cJSON *obj = cJSON_CreateObject();
    if (!obj || !cJSON_AddStringToObject(obj, "product", app->project_name) ||
        !cJSON_AddStringToObject(obj, "version", app->version) ||
        !cJSON_AddStringToObject(obj, "chip", CONFIG_IDF_TARGET) ||
        !cJSON_AddStringToObject(obj, "elf_sha256", elf) ||
        !cJSON_AddStringToObject(obj, "slot", running->label) ||
        !cJSON_AddBoolToObject(obj, "confirmed", valid) ||
        !cJSON_AddStringToObject(obj, "boot_id", boot_id) ||
        !cJSON_AddStringToObject(obj, "next_slot", next ? next->label : "") ||
        !cJSON_AddNumberToObject(obj, "max_image_bytes", next ? next->size : 0) ||
        !cJSON_AddBoolToObject(obj, "busy", transfer_in_progress()) ||
        !cJSON_PrintPreallocated(obj, json, sizeof(json), false)) {
        cJSON_Delete(obj);
        return reject(req, "500 Internal Server Error", "Cannot encode OTA status");
    }
    cJSON_Delete(obj);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static bool is_coordinator_image(const uint8_t *block)
{
    esp_image_header_t header;
    esp_app_desc_t desc;
    memcpy(&header, block, sizeof(header));
    memcpy(&desc, block + sizeof(header) + sizeof(esp_image_segment_header_t), sizeof(desc));
    return header.magic == ESP_IMAGE_HEADER_MAGIC && header.hash_appended == 1 &&
           header.chip_id == CONFIG_IDF_FIRMWARE_CHIP_ID &&
           desc.magic_word == ESP_APP_DESC_MAGIC_WORD &&
           memcmp(desc.project_name, "esp32_zigbee3", sizeof("esp32_zigbee3")) == 0;
}

static esp_err_t remember_network(void)
{
    if (!zigbee_core_is_ready() || !esp_zb_lock_acquire(pdMS_TO_TICKS(1500))) return ESP_ERR_INVALID_STATE;
    network_id_t id = network_id();
    bool saved = nvs_cache_save_dirty();
    esp_zb_lock_release();
    if (!saved) return ESP_FAIL;
    nvs_handle_t db;
    esp_err_t err = nvs_open("fw_ota", NVS_READWRITE, &db);
    if (err == ESP_OK) {
        err = nvs_set_blob(db, "network", &id, sizeof(id));
        if (err == ESP_OK) err = nvs_commit(db);
        nvs_close(db);
    }
    return err;
}

static esp_err_t receive_image(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    esp_ota_img_states_t state;
    if (!next || next == running || !zigbee_core_is_ready() ||
        esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_VALID)
        return reject(req, "409 Conflict", "Coordinator not ready");
    if (req->content_len < BLOCK_SIZE || req->content_len > next->size)
        return reject(req, "400 Bad Request", "Image size outside slot limits");
    uint8_t *block = malloc(BLOCK_SIZE);
    if (!block) return reject(req, "503 Service Unavailable", "Out of memory");

    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    esp_ota_handle_t handle = 0;
    esp_err_t err = ESP_FAIL;
    const char *status = "400 Bad Request";
    const char *reason = "Transfer interrupted or invalid image";
    // ESP-IDF appends the SHA-256 of the entire image before the digest.
    // Check the exact HTTP body, including a digest split across reads.
    const size_t payload_size = req->content_len - SHA_BYTES;
    uint8_t expected[SHA_BYTES];
    size_t received = 0;
    int64_t deadline = esp_timer_get_time() + 180000000LL;
    if (mbedtls_sha256_starts(&sha, 0) != 0) goto done;
    while (received < req->content_len) {
        size_t count = req->content_len - received;
        if (count > BLOCK_SIZE) count = BLOCK_SIZE;
        for (size_t used = 0; used < count;) {
            if (esp_timer_get_time() >= deadline) goto done;
            int n = httpd_req_recv(req, (char *)block + used, count - used);
            if (n <= 0) goto done;
            used += n;
        }
        if (received == 0) {
            if (!is_coordinator_image(block)) { reason = "Wrong product or chip"; goto done; }
            if (esp_ota_begin(next, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) goto done;
        }
        size_t payload = received < payload_size ? payload_size - received : 0;
        if (payload > count) payload = count;
        if (payload < count)
            memcpy(expected + (received + payload - payload_size), block + payload, count - payload);
        if ((payload && mbedtls_sha256_update(&sha, block, payload) != 0) ||
            esp_ota_write(handle, block, count) != ESP_OK) goto done;
        received += count;
    }
    uint8_t actual[SHA_BYTES];
    if (mbedtls_sha256_finish(&sha, actual) != 0) goto done;
    if (memcmp(actual, expected, sizeof(actual)) != 0) {
        reason = "Invalid image SHA-256";
        goto done;
    }
    err = esp_ota_end(handle);
    handle = 0; // IDF releases the handle even on validation failure.
    if (err == ESP_OK) err = remember_network();
    if (err == ESP_OK) err = esp_ota_set_boot_partition(next);
done:
    if (handle) esp_ota_abort(handle);
    mbedtls_sha256_free(&sha);
    free(block);
    if (err != ESP_OK) return reject(req, status, reason);
    httpd_resp_sendstr(req, "Image verified. Rebooting.");
    return ESP_OK;
}

// Keep the reservation after selecting the new slot, even if the peer disconnects
// before receiving its response. A competing writer must never erase that image.
static void finish_upload(esp_err_t result)
{
    if (result == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(300));
        esp_restart();
    } else {
        release_transfer();
    }
}

// Reject an automatic retry after a reboot on either HTTP endpoint.
static bool current_boot(httpd_req_t *req)
{
    char requested[sizeof(boot_id)];
    return httpd_req_get_hdr_value_str(req, "X-OTA-Boot-ID", requested, sizeof(requested)) == ESP_OK &&
           strcmp(requested, boot_id) == 0;
}

static esp_err_t cli_upload(httpd_req_t *req)
{
    if (!current_boot(req)) return reject(req, "409 Conflict", "Coordinator has restarted; refresh OTA status");
    if (!claim_transfer()) return reject(req, "409 Conflict", "Update already in progress");
    esp_err_t result = receive_image(req);
    finish_upload(result);
    return result;
}

static void panel_worker(void *arg)
{
    httpd_req_t *req = arg;
    esp_err_t result = receive_image(req);
    // An early rejection may leave bytes of the image unread on the socket.
    if (result != ESP_OK) shutdown(httpd_req_to_sockfd(req), SHUT_RDWR);
    httpd_req_async_handler_complete(req);
    finish_upload(result);
    vTaskDelete(NULL);
}

static esp_err_t panel_upload(httpd_req_t *req)
{
    if (!current_boot(req))
        return reject(req, "409 Conflict", "Coordinator has restarted; refresh OTA status");
    if (!claim_transfer()) return reject(req, "409 Conflict", "Update already in progress");
    httpd_req_t *copy = NULL;
    if (httpd_req_async_handler_begin(req, &copy) != ESP_OK) {
        release_transfer();
        return reject(req, "503 Service Unavailable", "Cannot start OTA worker");
    }
    if (xTaskCreate(panel_worker, "panel_ota", 8192, copy, 4, NULL) != pdPASS) {
        // The original handler still owns the server thread in this branch.
        httpd_req_async_handler_complete(copy);
        release_transfer();
        return reject(req, "503 Service Unavailable", "Cannot start OTA worker");
    }
    return ESP_OK;
}

esp_err_t coordinator_ota_register_panel(httpd_handle_t server)
{
    const httpd_uri_t get = { .uri = "/api/ota", .method = HTTP_GET, .handler = send_info };
    const httpd_uri_t post = { .uri = "/api/ota", .method = HTTP_POST, .handler = panel_upload };
    esp_err_t err = httpd_register_uri_handler(server, &get);
    return err == ESP_OK ? httpd_register_uri_handler(server, &post) : err;
}

// A request only starts discovery. The Zigbee callback verifies the mapping.
static esp_err_t cli_rediscover(httpd_req_t *req)
{
    char value[17];
    if (req->content_len ||
        httpd_req_get_hdr_value_str(req, "X-IEEE", value, sizeof(value)) != ESP_OK ||
        strlen(value) != 16 || strspn(value, "0123456789abcdefABCDEF") != 16)
        return reject(req, "400 Bad Request", "Expected 16 hexadecimal IEEE digits");
    uint64_t ieee = strtoull(value, NULL, 16);
    if (!claim_transfer()) return reject(req, "409 Conflict", "Busy");
    bool ok = false;
    if (zigbee_core_is_ready() && esp_zb_lock_acquire(pdMS_TO_TICKS(1000))) {
        ok = zigbee_rediscover(ieee);
        esp_zb_lock_release();
    }
    release_transfer();
    return ok ? httpd_resp_sendstr(req, "Lookup started") : reject(req, "409 Conflict", "Not ready or pending");
}

esp_err_t coordinator_ota_start_server(void)
{
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 8082;
    config.ctrl_port = 8083;
    config.stack_size = 8192;
    config.max_open_sockets = 2;
    config.lru_purge_enable = true;
    const httpd_uri_t get = { .uri = "/ota", .method = HTTP_GET, .handler = send_info };
    const httpd_uri_t post = { .uri = "/ota", .method = HTTP_POST, .handler = cli_upload };
    const httpd_uri_t lookup = { .uri = "/rediscover", .method = HTTP_POST, .handler = cli_rediscover };
    esp_err_t err = httpd_start(&server, &config);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &get);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &post);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &lookup);
    if (err != ESP_OK && server) httpd_stop(server);
    if (err == ESP_OK && trial) xEventGroupSetBits(health, SERVER_READY);
    return err;
}
