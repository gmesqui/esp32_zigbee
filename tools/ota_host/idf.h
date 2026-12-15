#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1
#define CONFIG_IDF_TARGET "esp32c6"
#define CONFIG_IDF_FIRMWARE_CHIP_ID 13
#define ESP_IMAGE_HEADER_MAGIC 0xe9
#define ESP_APP_DESC_MAGIC_WORD 0xabcd5432
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM -2
#define ESP_ERR_INVALID_STATE -3
#define ESP_OTA_IMG_VALID 2
#define ESP_OTA_IMG_PENDING_VERIFY 1
#define OTA_WITH_SEQUENTIAL_WRITES 0
#define ESP_ERROR_CHECK(x) assert((x) == ESP_OK)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
#define BIT0 1
#define BIT1 2
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdMS_TO_TICKS(x) (x)
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define NVS_READONLY 0
#define NVS_READWRITE 1
#define NVS_FAKE_FLAGS 0
#define MAX_DEVICES 32
#define HTTP_GET 0
#define HTTP_POST 1
#define HTTPD_DEFAULT_CONFIG() ((httpd_config_t){0})

typedef int esp_err_t, esp_ota_img_states_t, esp_ota_handle_t, nvs_handle_t, portMUX_TYPE;
typedef unsigned EventBits_t;
typedef void *EventGroupHandle_t, *httpd_handle_t;
typedef struct {
    char label[16];
    size_t size;
} esp_partition_t;
typedef struct {
    uint64_t ieee_addr;
} device_record_t;
typedef struct {
    uint8_t magic, unused[11];
    uint16_t chip_id;
    uint8_t tail[10];
} esp_image_header_t;
typedef struct {
    uint32_t addr, size;
} esp_image_segment_header_t;
typedef struct {
    uint32_t magic_word;
    uint8_t pad[12];
    char version[32], project_name[32];
    uint8_t pad2[64], app_elf_sha256[32], tail[80];
} esp_app_desc_t;
typedef struct {
    const char *signature, *digest, *proof, *requested_boot;
    bool panel_authorized;
    size_t content_len, offset, available;
    char status[40], reply[512];
} httpd_req_t;
typedef esp_err_t (*handler_t)(httpd_req_t *);
typedef struct {
    const char *uri;
    int method;
    handler_t handler;
    void *user_ctx;
} httpd_uri_t;
typedef struct {
    int server_port, ctrl_port, stack_size, max_open_sockets;
    bool lru_purge_enable;
} httpd_config_t;

const esp_partition_t *esp_ota_get_running_partition(void);
const esp_partition_t *esp_ota_get_next_update_partition(void *);
int esp_ota_get_state_partition(const esp_partition_t *, int *);
int esp_ota_mark_app_valid_cancel_rollback(void);
int esp_ota_mark_app_invalid_rollback_and_reboot(void);
int esp_ota_begin(const esp_partition_t *, int, int *);
int esp_ota_write(int, const void *, size_t);
int esp_ota_end(int);
void esp_ota_abort(int);
int esp_ota_set_boot_partition(const esp_partition_t *);
const esp_app_desc_t *esp_app_get_description(void);
bool zigbee_core_is_ready(void);
bool esp_zb_lock_acquire(unsigned);
void esp_zb_lock_release(void);
uint16_t esp_zb_get_pan_id(void);
uint8_t esp_zb_get_current_channel(void);
void esp_zb_get_extended_pan_id(uint8_t *);
const device_record_t *dm_get_by_index(int);
const device_record_t *dm_find_by_ieee(uint64_t);
bool nvs_cache_save_dirty(void);
int nvs_open(const char *, int, int *);
int nvs_set_blob(int, const char *, const void *, size_t);
int nvs_get_blob(int, const char *, void *, size_t *);
int nvs_commit(int);
void nvs_close(int);
void esp_fill_random(void *, size_t);
int64_t esp_timer_get_time(void);
void esp_restart(void);
void *xEventGroupCreate(void);
unsigned xEventGroupWaitBits(void *, unsigned, int, int, int);
void xEventGroupSetBits(void *, unsigned);
int xTaskCreate(void (*)(void *), const char *, int, void *, int, void *);
void vTaskDelete(void *);
void vTaskDelay(unsigned);
int httpd_start(httpd_handle_t *, httpd_config_t *);
int httpd_stop(httpd_handle_t);
int httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *);
int httpd_req_get_hdr_value_str(httpd_req_t *, const char *, char *, size_t);
bool gateway_can_write(httpd_req_t *);
bool gateway_panel_authorized(httpd_req_t *);
int httpd_req_to_sockfd(httpd_req_t *);
int httpd_req_recv(httpd_req_t *, char *, size_t);
int httpd_resp_sendstr(httpd_req_t *, const char *);
void httpd_resp_set_type(httpd_req_t *, const char *);
void httpd_resp_set_hdr(httpd_req_t *, const char *, const char *);
void httpd_resp_set_status(httpd_req_t *, const char *);
int httpd_req_async_handler_begin(httpd_req_t *, httpd_req_t **);
int httpd_req_async_handler_complete(httpd_req_t *);
