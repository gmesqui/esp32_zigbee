#include "host.h"
#include "device_endpoint.h"
#include "gateway_access.h"
#include "command_watch.h"
#include "nvs_cache.h"
#include "ws_model.h"
#include "ws_protocol.h"
#include "client_actions.h"
#include "cJSON.h"
#include <assert.h>

typedef struct {
    char key[24];
    uint8_t value[4096];
    size_t len;
} StoredBlob;
static StoredBlob blobs[40];
static StoredBlob *lookup(const char *key)
{
    StoredBlob *empty = NULL;
    for (unsigned i = 0; i < 40; ++i) {
        if (!strcmp(blobs[i].key, key))
            return &blobs[i];
        if (!empty && !blobs[i].len)
            empty = &blobs[i];
    }
    return empty;
}
static int nvs_open_error;
int nvs_open(const char *s, int mode, nvs_handle_t *h)
{
    if (nvs_open_error) return nvs_open_error;
    *h = 1;
    return 0;
}
int nvs_get_blob(int h, const char *k, void *out, size_t *n)
{
    StoredBlob *b = lookup(k);
    if (!b || !b->len)
        return 1;
    if (out) {
        if (*n < b->len)
            return 2;
        memcpy(out, b->value, b->len);
    }
    *n = b->len;
    return 0;
}
int nvs_set_blob(int h, const char *k, const void *in, size_t n)
{
    StoredBlob *b = lookup(k);
    assert(b && n <= sizeof(b->value));
    snprintf(b->key, sizeof(b->key), "%s", k);
    memcpy(b->value, in, n);
    b->len = n;
    return 0;
}
int nvs_erase_key(int h, const char *k)
{
    memset(lookup(k), 0, sizeof(StoredBlob));
    return 0;
}
int nvs_erase_all(int h)
{
    memset(blobs, 0, sizeof(blobs));
    return 0;
}
void nvs_close(int h) {}
int nvs_commit(int h)
{
    return 0;
}
void esp_fill_random(void *out, size_t n)
{
    memset(out, 0xa7, n);
}
int mbedtls_pkcs5_pbkdf2_hmac_ext(mbedtls_md_type_t type, const unsigned char *password, size_t plen,
                                  const unsigned char *salt, size_t slen, unsigned int iterations,
                                  uint32_t length, unsigned char *out)
{
    assert(type == MBEDTLS_MD_SHA256 && plen && slen);
    for (uint32_t i = 0; i < length; ++i)
        out[i] = password[i % plen] ^ salt[i % slen] ^ (unsigned char)(iterations + i);
    return 0;
}
static const char *header(httpd_req_t *r, const char *name)
{
    if (!strcmp(name, "X-Confirm-Action")) return r->confirmation;
    if (!strcmp(name, "Cookie")) return r->cookie;
    return r->auth;
}
size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *name)
{
    const char *value = header(r, name);
    return value ? strlen(value) : 0;
}
int httpd_req_get_hdr_value_str(httpd_req_t *r, const char *name, char *b, size_t n)
{
    const char *value = header(r, name);
    return value && snprintf(b, n, "%s", value) < (int)n ? 0 : 1;
}
int httpd_resp_set_hdr(httpd_req_t *r, const char *name, const char *value)
{
    assert(!strcmp(name, "Set-Cookie"));
    r->set_cookie = value;
    return 0;
}
const esp_app_desc_t *esp_app_get_description(void)
{
    static esp_app_desc_t app = {"test"};
    return &app;
}
static int64_t clock_us;
int64_t esp_timer_get_time(void)
{
    return clock_us;
}
uint32_t utils_uptime_ms(void)
{
    return (uint32_t)(clock_us / 1000);
}
void utils_ieee_to_str(uint64_t n, char *out, size_t len)
{
    snprintf(out, len, "0x%016llX", (unsigned long long)n);
}
const char *utils_cluster_name(uint16_t n)
{
    return "OnOff";
}
const char *utils_device_state_name(int n)
{
    return "configured";
}
const char *utils_device_type_name(uint16_t n)
{
    return "switch";
}
const char *utils_power_source_name(uint8_t n)
{
    return n == 3 ? "battery" : (n == 0 ? "unknown" : "mains");
}
bool utils_power_source_may_have_battery(uint8_t n)
{
    return n == 0 || n == 3 || n == 5;
}
uint16_t rc_effective_max_interval(bool s)
{
    return 300;
}
static attr_cache_entry_t attrs[] = {
    {.endpoint_id = 1, .cluster_id = 6, .attr_type = 0x10, .value = {0}},
    {.endpoint_id = 4, .cluster_id = 6, .attr_type = 0x10, .value = {1}}};
size_t zcl_get_cached_attrs(uint64_t ieee, attr_cache_entry_t *out, size_t cap)
{
    memcpy(out, attrs, sizeof(attrs));
    return 2;
}
uint32_t esp_random(void)
{
    static uint32_t sequence;
    return ++sequence;
}
bool ws_transport_notify_inventory(void)
{
    return true;
}
static unsigned dispatches, observed_endpoint, scheduled;
static void (*alarms[4])(uint8_t);
static uint8_t alarm_slots[4];
bool esp_zb_lock_acquire(unsigned t)
{
    return true;
}
void esp_zb_lock_release(void) {}
bool utils_str_to_ieee(const char *s, uint64_t *value)
{
    char *end = NULL;
    *value = strtoull(s, &end, 16);
    return end != s && *end == 0;
}
void esp_zb_scheduler_alarm(void (*callback)(uint8_t), uint8_t slot, uint32_t delay)
{
    assert(scheduled < 4);
    alarms[scheduled] = callback;
    alarm_slots[scheduled++] = slot;
}
void esp_zb_zcl_on_off_cmd_req(esp_zb_zcl_on_off_cmd_t *cmd)
{
    observed_endpoint = cmd->zcl_basic_cmd.dst_endpoint;
    ++dispatches;
}
void esp_zb_zcl_read_attr_cmd_req(esp_zb_zcl_read_attr_cmd_t *cmd)
{
    assert(observed_endpoint == cmd->zcl_basic_cmd.dst_endpoint);
}
void esp_zb_zcl_level_move_to_level_with_onoff_cmd_req(esp_zb_zcl_move_to_level_cmd_t *cmd) {}
static void cache_reboot(void)
{
    dm_init();
    device_record_t *a = dm_get_or_create(11, 10), *b = dm_get_or_create(22, 20);
    assert(nvs_cache_save_dirty());
    nvs_cache_delete_device(dm_remove(a));
    dm_init();
    assert(nvs_cache_load());
    b = dm_find_by_ieee(22);
    assert(dm_index_of(b) == 1);
    StoredBlob *saved = lookup("dt3_d01");
    nvs_set_blob(1, "dt3_d07", saved->value, saved->len);
    dm_init();
    assert(nvs_cache_load());
    assert(!lookup("dt3_d07")->len);
    nvs_cache_delete_device(dm_remove(dm_find_by_ieee(22)));
    dm_init();
    assert(!nvs_cache_load() && !dm_find_by_ieee(22));
}
static void observed_write(void)
{
    command_origin_t sender = {.fd = 2, .session = 3, .msg_id = 4}, result;
    bool ok = false;
    uint8_t on = 1, off = 0;
    uint32_t ticket = command_watch_start(22, 4, true, sender);
    assert(ticket && !command_watch_start(22, 4, false, sender));
    assert(!command_watch_observe(22, 4, 6, 0, 0x10, &on)); // pre-dispatch sample
    assert(command_watch_dispatched(ticket));
    assert(!command_watch_observe(22, 1, 6, 0, 0x10, &on));
    assert(!command_watch_observe(22, 4, 6, 0, 0x10, &off));
    assert(!command_watch_result(&result, &ok));
    assert(command_watch_observe(22, 4, 6, 0, 0x10, &on));
    assert(command_watch_result(&result, &ok) && ok && result.session == 3 && result.msg_id == 4);
    ws_client_session_snapshot_t current = {
        .active = true, .sockfd = result.fd, .session_id = result.session};
    assert(ws_client_session_is_target(&current, result.fd, result.session));
    current.session_id++; // Same descriptor has been assigned to a new connection.
    assert(!ws_client_session_is_target(&current, result.fd, result.session));
    ticket = command_watch_start(22, 1, true, sender);
    clock_us += 5000000;
    assert(!command_watch_dispatched(ticket));
    assert(command_watch_result(&result, &ok) && !ok);
}
static unsigned inventories, states, finals, large_sensors;
static bool denied, last_allowed;
static bool capture(const char *payload, void *ctx)
{
    assert(strlen(payload) < WS_STREAM_FRAME_MAX);
    cJSON *j = cJSON_Parse(payload);
    assert(j);
    const char *type = cJSON_GetObjectItem(j, "type")->valuestring;
    cJSON *d = cJSON_GetObjectItem(j, "data");
    if (!strcmp(type, "authorize_result")) {
        assert(cJSON_GetObjectItem(j, "reply_to")->valueint == 8);
        last_allowed = cJSON_IsTrue(cJSON_GetObjectItem(d, "authorized"));
        assert(!strstr(payload, "operator"));
    }
    if (!strcmp(type, "error"))
        denied = !strcmp(cJSON_GetObjectItem(d, "code")->valuestring, "unauthorized");
    cJSON *item = cJSON_GetArrayItem(cJSON_GetObjectItem(d, "devices"), 0);
    if (cJSON_IsTrue(cJSON_GetObjectItem(d, "final")))
        ++finals;
    if (item) {
        const char *id = cJSON_GetObjectItem(item, "device_id")->valuestring;
        if (!strcmp(type, "inventory_chunk")) {
            ++inventories;
            if (!strcmp(id, "0xF4B3B1FFFE523696")) {
                char *encoded = cJSON_PrintUnformatted(item);
                assert(encoded && strlen(encoded) > 768);
                assert(strstr(encoded, "\"model\":\"SNZB-02D\""));
                assert(strstr(encoded, "\"temperature_sensor\""));
                assert(strstr(encoded, "\"humidity_sensor\""));
                cJSON_free(encoded);
                ++large_sensors;
            }
        }
        if (!strcmp(type, "state_chunk")) {
            ++states;
            cJSON *state = cJSON_GetObjectItem(cJSON_GetObjectItem(item, "state"), "state");
            if (!strcmp(id, "0x0000000000000016"))
                assert(!strcmp(cJSON_GetObjectItem(state, "value")->valuestring, "OFF"));
            if (strstr(id, "/ep/4"))
                assert(!strcmp(cJSON_GetObjectItem(state, "value")->valuestring, "ON"));
        }
    }
    cJSON_Delete(j);
    return true;
}
static void streams(void)
{
    dm_init();
    device_record_t *dev = dm_get_or_create(22, 20);
    dev->state = DEV_STATE_CONFIGURED;
    dev->endpoint_count = 4;
    for (unsigned i = 0; i < 4; i++) {
        endpoint_record_t *ep = &dev->endpoints[i];
        ep->endpoint_id = 4 - i;
        ep->in_cluster_count = 1;
        ep->in_clusters[0] = 6;
    }
    assert(device_cluster_endpoint(dev, 6, 0) == 1 && device_cluster_endpoint(dev, 6, 4) == 4);
    char id[19];
    uint8_t ep;
    assert(device_split_id("0x0000000000000016/ep/4", id, &ep) && ep == 4);
    assert(!device_split_id("0x0000000000000016/ep/04", id, &ep));
    // This sensor's endpoint descriptors and reporting diagnostic exceeded the
    // old 768-byte item buffer even though its neighbors still fit.
    device_record_t *sensor = dm_get_or_create(0xF4B3B1FFFE523696ULL, 0xC4DF);
    strcpy(sensor->model, "SNZB-02D");
    strcpy(sensor->manufacturer, "SONOFF");
    sensor->state = DEV_STATE_CONFIGURED;
    sensor->online = sensor->is_sleepy = sensor->reporting_configured = true;
    sensor->power_source = 3;
    sensor->radio_metrics_valid = true;
    sensor->last_lqi = 158;
    sensor->last_rssi = -49;
    sensor->last_seen_ms = 462624000;
    sensor->endpoint_count = 1;
    sensor->endpoints[0] = (endpoint_record_t){
        .endpoint_id = 1, .profile_id = 260, .device_id = 770,
        .in_cluster_count = 8, .in_clusters = {0, 1, 3, 32, 1026, 1029, 64599, 64529},
        .out_cluster_count = 1, .out_clusters = {25}};
    sensor->report_cfg_record_count = 1;
    sensor->report_cfg_records[0] = (report_cfg_record_t){
        .endpoint = 1, .cluster_id = 1, .attr_id = 32, .status = 0x86,
        .result = REPORT_CFG_RESULT_UNSUPPORTED};
    assert(ws_protocol_send_snapshot(capture, NULL) && inventories == 5 && states == 5 &&
           large_sensors == 1 && finals == 2);
    char buf[128], *p = buf;
    uint8_t light[8] = {0x21, 0x4e}, pressure[8] = {0xf5, 3};
    ws_model_append_attr_value_object(&p, buf + sizeof(buf), 0x400, 0, 0x21, light, 0);
    assert(strstr(buf, "100.0000") && strstr(buf, "lx"));
    p = buf;
    ws_model_append_attr_value_object(&p, buf + sizeof(buf), 0x403, 0, 0x29, pressure, 0);
    assert(strstr(buf, "1013") && strstr(buf, "hPa"));
}
static void access_control(void)
{
    gateway_access_init();
    httpd_req_t req = {0};
    assert(!gateway_can_write(&req));
    gateway_session_start(&req);
    req.cookie = req.set_cookie;
    assert(gateway_can_write(&req));
    assert(!gateway_confirms_action(&req, "zigbee-factory-reset"));
    req.confirmation = "erase-device-cache";
    assert(!gateway_confirms_action(&req, "zigbee-factory-reset"));
    req.confirmation = "zigbee-factory-reset";
    assert(gateway_confirms_action(&req, "zigbee-factory-reset"));
    gateway_session_end(&req);
    req.cookie = "zigbee_session=; Path=/";
    assert(!gateway_can_write(&req));
    const char *cmd =
        "{\"type\":\"cmd\",\"msg_id\":9,\"data\":{\"device_id\":\"0x0000000000000016/ep/"
        "4\",\"cluster\":\"onoff\",\"command\":\"set\",\"params\":{\"state\":true}}}";
    ws_client_session_init();
    assert(ws_client_session_open(NULL, 2, true));
    ws_client_session_snapshot_t session;
    assert(ws_client_session_get(2, &session));
    ws_protocol_receive(cmd, capture, NULL, &session);
    assert(!denied && !dispatches);
    ws_protocol_receive("{\"type\":\"authorize\",\"msg_id\":8,\"data\":{}}", capture, NULL, &session);
    assert(last_allowed && ws_client_session_get(2, &session) && session.may_write);
    ws_protocol_receive("{\"type\":\"authorize\",\"msg_id\":8,\"data\":{\"token\":\"incorrect\"}}",
                        capture, NULL, &session);
    assert(last_allowed && ws_client_session_get(2, &session) && session.may_write);
    ws_protocol_receive(cmd, capture, NULL, &session);
    assert(scheduled == 2 && !dispatches);
    command_origin_t origin;
    bool applied = false;
    uint8_t on = 1;
    assert(!command_watch_observe(22, 4, 6, 0, 0x10, &on));
    for (unsigned i = 0; i < scheduled; ++i)
        alarms[i](alarm_slots[i]);
    assert(dispatches == 1 && observed_endpoint == 4 && !command_watch_result(&origin, &applied));
    assert(!command_watch_observe(22, 1, 6, 0, 0x10, &on));
    assert(command_watch_observe(22, 4, 6, 0, 0x10, &on));
    assert(command_watch_result(&origin, &applied) && applied && origin.msg_id == 9 &&
           origin.session == session.session_id);
    uint32_t previous = session.session_id;
    assert(ws_client_session_close(2) && ws_client_session_open(NULL, 2, false));
    assert(!ws_client_session_set_access(2, previous, true));
    assert(ws_client_session_get(2, &session) && !session.may_write);
    ws_protocol_receive("{\"type\":\"authorize\",\"msg_id\":8,\"data\":{}}", capture, NULL,
                        &session);
    assert(!last_allowed);
}
int main(void)
{
    httpd_req_t login = {0};
    nvs_open_error = 2;
    gateway_access_init();
    assert(!gateway_password_configured() && !gateway_password_setup_allowed());
    assert(!gateway_password_set("correct-horse-battery"));
    nvs_open_error = 0;
    gateway_access_init();
    assert(!gateway_password_configured() && gateway_password_setup_allowed());
    assert(gateway_password_set("correct-horse-battery"));
    assert(gateway_password_configured() && !gateway_password_setup_allowed());
    assert(gateway_password_matches("correct-horse-battery"));
    assert(!gateway_password_matches("wrong-password"));
    assert(!gateway_password_set("replacement-password"));
    gateway_session_start(&login);
    login.cookie = login.set_cookie;
    assert(gateway_panel_authorized(&login));
    gateway_session_end(&login);
    login.cookie = "zigbee_session=; Path=/";
    assert(!gateway_panel_authorized(&login));
    cache_reboot();
    observed_write();
    streams();
    access_control();
    puts("PASS: NVS migration/removal, observed writes, endpoints, snapshots, units, HTTP and WS "
         "authorization");
}
