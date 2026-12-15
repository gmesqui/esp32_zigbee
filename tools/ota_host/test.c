// Run the production HTTP handlers with the IDF mbedTLS library and a simulated inactive slot.
#include "coordinator_ota.c"
#include "fixture.h"

static uint8_t input[8301], flash[sizeof(input)];
static size_t flashed;
static const esp_partition_t current = {"ota_0", 12000}, target = {"ota_1", 12000};
static esp_app_desc_t app = {.version = "test", .project_name = "esp32_zigbee3"};
static handler_t panel[2], cli[2];
static bool boot_selected, started, valid = true, save_network = true;
static int restarts, aborted, finished, start_failure, send_failure;
static unsigned random_counter;
static void (*worker)(void *);
static void *worker_arg;
static httpd_req_t request(void)
{
    return (httpd_req_t){.panel_authorized = true,
                         .requested_boot = "0101010101010101",
                         .signature = release_sig,
                         .proof = upload_sig,
                         .digest = digest_b64,
                         .content_len = sizeof(input),
                         .available = sizeof(input)};
}

const esp_partition_t *esp_ota_get_running_partition(void)
{
    return &current;
}
const esp_partition_t *esp_ota_get_next_update_partition(void *start)
{
    return &target;
}
int esp_ota_get_state_partition(const esp_partition_t *p, int *out)
{
    *out = valid ? ESP_OTA_IMG_VALID : ESP_OTA_IMG_PENDING_VERIFY;
    return 0;
}
int esp_ota_mark_app_valid_cancel_rollback(void)
{
    return 0;
}
int esp_ota_mark_app_invalid_rollback_and_reboot(void)
{
    abort();
}
int esp_ota_begin(const esp_partition_t *p, int mode, int *out)
{
    assert(p == &target && !boot_selected && !started);
    started = true;
    flashed = 0;
    *out = 4;
    return ESP_OK;
}
int esp_ota_write(int h, const void *data, size_t n)
{
    assert(h == 4 && flashed + n <= sizeof(flash));
    memcpy(flash + flashed, data, n);
    flashed += n;
    return 0;
}
int esp_ota_end(int h)
{
    assert(started && h == 4 && flashed == sizeof(input));
    started = false;
    return 0;
}
void esp_ota_abort(int h)
{
    assert(started && h == 4);
    started = false;
    ++aborted;
}
int esp_ota_set_boot_partition(const esp_partition_t *p)
{
    assert(p == &target && save_network && !memcmp(input, flash, sizeof(input)));
    boot_selected = true;
    return 0;
}
const esp_app_desc_t *esp_app_get_description(void)
{
    return &app;
}
bool zigbee_core_is_ready(void)
{
    return true;
}
bool esp_zb_lock_acquire(unsigned ms)
{
    return true;
}
void esp_zb_lock_release(void)
{
}
uint16_t esp_zb_get_pan_id(void)
{
    return 0x256b;
}
uint8_t esp_zb_get_current_channel(void)
{
    return 14;
}
void esp_zb_get_extended_pan_id(uint8_t *p)
{
    memset(p, 12, 8);
}
const device_record_t *dm_get_by_index(int i)
{
    return NULL;
}
const device_record_t *dm_find_by_ieee(uint64_t a)
{
    return NULL;
}
bool nvs_cache_save_dirty(void)
{
    return save_network;
}
int nvs_open(const char *n, int mode, int *db)
{
    *db = 1;
    return 0;
}
int nvs_set_blob(int db, const char *k, const void *p, size_t n)
{
    assert(!strcmp(k, "network"));
    return 0;
}
int nvs_get_blob(int db, const char *k, void *p, size_t *n)
{
    return -1;
}
int nvs_commit(int db)
{
    return 0;
}
void nvs_close(int db)
{
}
void esp_fill_random(void *p, size_t n)
{
    memset(p, ++random_counter, n);
}
int64_t esp_timer_get_time(void)
{
    return 100;
}
void esp_restart(void)
{
    assert(boot_selected && transfer_in_progress());
    httpd_req_t a = request(), b = request();
    assert(cli[HTTP_POST](&a) == ESP_FAIL && !strcmp(a.status, "409 Conflict"));
    assert(panel[HTTP_POST](&b) == ESP_FAIL && !strcmp(b.status, "409 Conflict"));
    ++restarts;
}
void *xEventGroupCreate(void)
{
    return (void *)1;
}
unsigned xEventGroupWaitBits(void *h, unsigned b, int a, int c, int t)
{
    return b;
}
void xEventGroupSetBits(void *h, unsigned b)
{
}
int xTaskCreate(void (*f)(void *), const char *name, int stack, void *arg, int priority,
                void *handle)
{
    if (start_failure == 2)
        return 0;
    assert(!worker && !strcmp(name, "panel_ota"));
    worker = f;
    worker_arg = arg;
    return pdPASS;
}
void vTaskDelete(void *t)
{
}
void vTaskDelay(unsigned ms)
{
}
int httpd_start(httpd_handle_t *s, httpd_config_t *c)
{
    assert(c->server_port == 8082);
    *s = cli;
    return 0;
}
int httpd_stop(httpd_handle_t s)
{
    return 0;
}
int httpd_register_uri_handler(httpd_handle_t s, const httpd_uri_t *uri)
{
    assert(!strcmp(uri->uri, (s == panel) ? "/api/ota" : "/ota"));
    ((handler_t *)s)[uri->method] = uri->handler;
    return 0;
}
int httpd_req_get_hdr_value_str(httpd_req_t *r, const char *key, char *out, size_t cap)
{
    const char *v = NULL;
    if (!strcmp(key, "X-Image-SHA256"))
        v = r->digest;
    if (!strcmp(key, "X-Upload-Signature"))
        v = r->proof;
    if (!strcmp(key, "X-Image-Signature"))
        v = r->signature;
    if (!strcmp(key, "X-OTA-Boot-ID"))
        v = r->requested_boot;
    if (!v || strlen(v) >= cap)
        return ESP_FAIL;
    strcpy(out, v);
    return ESP_OK;
}
bool gateway_can_write(httpd_req_t *r)
{
    return gateway_panel_authorized(r);
}
bool gateway_panel_authorized(httpd_req_t *r)
{
    return r->panel_authorized;
}
int httpd_req_to_sockfd(httpd_req_t *r)
{
    return -1;
}
int httpd_req_recv(httpd_req_t *r, char *out, size_t n)
{
    if (r->offset == r->available)
        return -1;
    if (n > 37)
        n = 37;
    if (n > r->available - r->offset)
        n = r->available - r->offset;
    memcpy(out, input + r->offset, n);
    r->offset += n;
    return n;
}
int httpd_resp_sendstr(httpd_req_t *r, const char *v)
{
    snprintf(r->reply, sizeof(r->reply), "%s", v);
    return send_failure ? -1 : 0;
}
void httpd_resp_set_type(httpd_req_t *r, const char *v)
{
}
void httpd_resp_set_hdr(httpd_req_t *r, const char *key, const char *v)
{
}
void httpd_resp_set_status(httpd_req_t *r, const char *v)
{
    snprintf(r->status, sizeof(r->status), "%s", v);
}
int httpd_req_async_handler_begin(httpd_req_t *r, httpd_req_t **copy)
{
    *copy = r;
    return start_failure == 1 ? -1 : 0;
}
int httpd_req_async_handler_complete(httpd_req_t *r)
{
    ++finished;
    return 0;
}

static void run_worker(void)
{
    assert(worker);
    worker(worker_arg);
    worker = NULL;
}
static void check_info(bool busy)
{
    httpd_req_t r = request();
    assert(panel[HTTP_GET](&r) == 0);
    cJSON *j = cJSON_Parse(r.reply);
    assert(j && cJSON_IsTrue(cJSON_GetObjectItem(j, "busy")) == busy);
    assert(!strcmp(cJSON_GetObjectItem(j, "product")->valuestring, "esp32_zigbee3"));
    assert(!strcmp(cJSON_GetObjectItem(j, "chip")->valuestring, "esp32c6"));
    assert(!strcmp(cJSON_GetObjectItem(j, "next_slot")->valuestring, "ota_1"));
    assert(!strcmp(cJSON_GetObjectItem(j, "slot")->valuestring, "ota_0"));
    assert(cJSON_GetObjectItem(j, "max_image_bytes")->valueint == target.size);
    assert(strlen(cJSON_GetObjectItem(j, "elf_sha256")->valuestring) == 64);
    assert(strlen(cJSON_GetObjectItem(j, "boot_id")->valuestring) == 16);
    assert(cJSON_IsTrue(cJSON_GetObjectItem(j, "confirmed")) == valid);
    assert(!cJSON_GetObjectItem(j, "nonce"));
    cJSON_Delete(j);
    assert(cli[HTTP_GET](&r) == 0);
    j = cJSON_Parse(r.reply);
    assert(j && strlen(cJSON_GetObjectItem(j, "nonce")->valuestring) == 64);
    cJSON_Delete(j);
}
static void reject_in_worker(httpd_req_t *r, const char *status)
{
    assert(panel[HTTP_POST](r) == 0 && worker);
    run_worker();
    assert(!boot_selected && !transfer_in_progress() && !strcmp(r->status, status));
}
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(input, 1, sizeof(input), f) == sizeof(input));
    fclose(f);
    coordinator_ota_init();
    assert(coordinator_ota_register_panel(panel) == 0 && coordinator_ota_start_server() == 0);
    check_info(false);
    httpd_req_t r = request();
    r.panel_authorized = false;
    assert(panel[HTTP_POST](&r) == ESP_FAIL && !strcmp(r.status, "401 Unauthorized"));
    r = request();
    r.panel_authorized = false;
    assert(panel[HTTP_POST](&r) == ESP_FAIL && !worker);
    r = request();
    r.requested_boot = NULL;
    assert(panel[HTTP_POST](&r) == ESP_FAIL && !strcmp(r.status, "409 Conflict") && !worker);
    r.requested_boot = "deadbeefdeadbeef";
    assert(panel[HTTP_POST](&r) == ESP_FAIL && !strcmp(r.status, "409 Conflict") && !worker);
    r = request();
    r.proof = NULL;
    assert(cli[HTTP_POST](&r) == ESP_FAIL && !strcmp(r.status, "403 Forbidden"));
    assert(!transfer_in_progress() && !boot_selected && !started);
    for (start_failure = 1; start_failure <= 2; ++start_failure) {
        r = request();
        assert(panel[HTTP_POST](&r) == ESP_FAIL && !strcmp(r.status, "503 Service Unavailable"));
        assert(!transfer_in_progress() && !worker);
    }
    start_failure = 0;
    r = request();
    r.content_len = target.size + 1;
    reject_in_worker(&r, "400 Bad Request");
    r = request();
    r.content_len = 17;
    reject_in_worker(&r, "400 Bad Request");
    valid = false;
    r = request();
    reject_in_worker(&r, "409 Conflict");
    valid = true;
    r = request();
    r.signature = NULL;
    reject_in_worker(&r, "403 Forbidden");
    r = request();
    r.signature = "?";
    reject_in_worker(&r, "403 Forbidden");
    input[12] ^= 1;
    r = request();
    reject_in_worker(&r, "400 Bad Request");
    input[12] ^= 1;
    input[80] ^= 1;
    r = request();
    reject_in_worker(&r, "400 Bad Request");
    input[80] ^= 1;
    assert(!aborted);
    input[sizeof(input) - 1] ^= 1;
    r = request();
    reject_in_worker(&r, "403 Forbidden");
    input[sizeof(input) - 1] ^= 1;
    r = request();
    r.signature = other_sig;
    reject_in_worker(&r, "403 Forbidden");
    r = request();
    r.available = 5000;
    reject_in_worker(&r, "400 Bad Request");
    assert(aborted == 3 && !restarts);
    save_network = false;
    r = request();
    reject_in_worker(&r, "400 Bad Request");
    save_network = true;
    r = request();
    r.proof = NULL;
    r.digest = NULL; // Browser sends the release signature under its panel session.
    assert(panel[HTTP_POST](&r) == 0 && transfer_in_progress());
    check_info(true); // HTTP task remains available while its worker owns the transfer.
    httpd_req_t other = request();
    assert(cli[HTTP_POST](&other) == ESP_FAIL && !strcmp(other.status, "409 Conflict"));
    assert(panel[HTTP_POST](&other) == ESP_FAIL && !strcmp(other.status, "409 Conflict"));
    send_failure = 1;
    run_worker();
    send_failure = 0;
    assert(restarts == 1 && boot_selected && transfer_in_progress() &&
           !strcmp(r.reply, "Image verified. Rebooting."));
    // Simulate the following boot. The dedicated CLI still requires both signatures.
    release_transfer();
    boot_selected = false;
    r = request();
    assert(cli[HTTP_POST](&r) == ESP_OK && restarts == 2 && boot_selected);
    release_transfer();
    boot_selected = false;
    r = request();
    assert(cli[HTTP_POST](&r) == ESP_FAIL && !strcmp(r.status, "403 Forbidden") && !boot_selected);
    puts("PASS: real ECDSA, complete image, token, legacy challenge, rollback prerequisite, "
         "bounds, partial read, async status, mutual exclusion through restart");
}
