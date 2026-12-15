#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define ESP_OK 0
#define ESP_ERR_NVS_NOT_FOUND 1
#define NVS_READONLY 0
#define NVS_READWRITE 1
#define COORD_ENDPOINT 1
#define ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT 1
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
#define ZB_LOG(...) ((void)0)
typedef int nvs_handle_t, esp_err_t, portMUX_TYPE;
typedef void *SemaphoreHandle_t;
typedef void *EventGroupHandle_t, *httpd_handle_t;
typedef struct {
    const char *auth;
    const char *confirmation;
    const char *cookie;
    const char *set_cookie;
} httpd_req_t;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define xSemaphoreCreateMutex() ((void *)1)
#define xSemaphoreGive(p) ((void)(p))
#define xSemaphoreTake(p, t) ((void)(p))
typedef struct {
    struct {
        unsigned src_endpoint, dst_endpoint;
        union {
            unsigned addr_short;
        } dst_addr_u;
    } zcl_basic_cmd;
    unsigned address_mode, clusterID, attr_number, on_off_cmd_id, level, transition_time;
    uint16_t *attr_field;
} esp_zb_zcl_read_attr_cmd_t;
void esp_zb_zcl_read_attr_cmd_req(esp_zb_zcl_read_attr_cmd_t *);
int nvs_open(const char *, int, nvs_handle_t *);
int nvs_get_blob(int, const char *, void *, size_t *);
int nvs_set_blob(int, const char *, const void *, size_t);
int nvs_erase_key(int, const char *);
int nvs_erase_all(int);
void nvs_close(int);
int nvs_commit(int);
typedef int mbedtls_md_type_t;
#define MBEDTLS_MD_SHA256 6
int mbedtls_pkcs5_pbkdf2_hmac_ext(mbedtls_md_type_t, const unsigned char *, size_t,
                                 const unsigned char *, size_t, unsigned int, uint32_t, unsigned char *);
void esp_fill_random(void *, size_t);
size_t httpd_req_get_hdr_value_len(httpd_req_t *, const char *);
int httpd_req_get_hdr_value_str(httpd_req_t *, const char *, char *, size_t);
int httpd_resp_set_hdr(httpd_req_t *, const char *, const char *);
typedef struct {
    char version[32];
} esp_app_desc_t;
const esp_app_desc_t *esp_app_get_description(void);
int64_t esp_timer_get_time(void);
uint32_t utils_uptime_ms(void);
void utils_ieee_to_str(uint64_t, char *, size_t);
const char *utils_cluster_name(uint16_t);
const char *utils_device_state_name(int);
const char *utils_device_type_name(uint16_t);
const char *utils_power_source_name(uint8_t);
bool utils_power_source_may_have_battery(uint8_t);
uint32_t rc_presence_offline_timeout_ms(bool);
uint32_t rc_presence_probe_timeout_ms(bool);
uint16_t rc_effective_max_interval(bool);
#define MAX_ATTR_CACHE 128
typedef struct {
    uint64_t ieee_addr;
    uint8_t endpoint_id;
    uint16_t cluster_id, attr_id;
    uint8_t attr_type, value[8];
    uint32_t last_update_ms;
    bool in_use;
} attr_cache_entry_t;
size_t zcl_get_cached_attrs(uint64_t, attr_cache_entry_t *, size_t);

typedef esp_zb_zcl_read_attr_cmd_t esp_zb_zcl_on_off_cmd_t, esp_zb_zcl_move_to_level_cmd_t;
#define ESP_ZB_ZCL_CMD_ON_OFF_OFF_ID 0
#define ESP_ZB_ZCL_CMD_ON_OFF_ON_ID 1
#define ESP_ZB_ZCL_CMD_ON_OFF_TOGGLE_ID 2
#define pdMS_TO_TICKS(t) (t)
bool esp_zb_lock_acquire(unsigned);
void esp_zb_lock_release(void);
void esp_zb_scheduler_alarm(void (*callback)(uint8_t), uint8_t slot, uint32_t delay);
void esp_zb_zcl_on_off_cmd_req(esp_zb_zcl_on_off_cmd_t *);
void esp_zb_zcl_level_move_to_level_with_onoff_cmd_req(esp_zb_zcl_move_to_level_cmd_t *);
void button_handler_set_permit_join_duration(uint8_t);
bool di_enqueue_async(void *);
bool rc_configure_device_async(void *);
bool utils_str_to_ieee(const char *id, uint64_t *value);

#define configASSERT(c)                                                                            \
    do {                                                                                           \
        if (!(c))                                                                                  \
            abort();                                                                               \
    } while (0)
uint32_t esp_random(void);
