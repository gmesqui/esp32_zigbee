#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef int esp_err_t;
typedef int nvs_handle_t;
typedef uint8_t esp_zb_ieee_addr_t[8];
enum { ESP_OK, ESP_ERR_INVALID_STATE, ESP_ERR_TIMEOUT, ESP_ERR_NVS_NOT_FOUND, ESP_FAIL };
enum { NVS_READONLY, NVS_READWRITE };
#define pdMS_TO_TICKS(ms) (ms)
#define ZB_LOG(...) ((void)0)

bool zigbee_core_is_ready(void);
bool button_handler_permit_join_active(void);
bool esp_zb_lock_acquire(int timeout);
void esp_zb_lock_release(void);
void esp_zb_get_extended_pan_id(esp_zb_ieee_addr_t addr);
void esp_zb_secur_link_key_exchange_required_set(bool required);
esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *db);
esp_err_t nvs_get_u64(nvs_handle_t db, const char *key, uint64_t *value);
esp_err_t nvs_set_u64(nvs_handle_t db, const char *key, uint64_t value);
esp_err_t nvs_commit(nvs_handle_t db);
void nvs_close(nvs_handle_t db);
