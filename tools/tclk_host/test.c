#include "tclk_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool ready, local_open, locked, busy, on_stack, required;
static bool has_nvs, read_error, commit_error, write_error;
static unsigned writes;
static uint64_t xpan = UINT64_C(0x1020304050607080);
static uint64_t staged, saved;

bool zigbee_core_is_ready(void) { return ready; }
bool button_handler_permit_join_active(void) { return local_open; }

bool esp_zb_lock_acquire(int timeout)
{
    assert(timeout > 0 && !locked && !on_stack);
    return locked = !busy;
}

void esp_zb_lock_release(void)
{
    assert(locked);
    locked = false;
}

void esp_zb_get_extended_pan_id(esp_zb_ieee_addr_t addr)
{
    assert(locked || on_stack);
    memcpy(addr, &xpan, sizeof(xpan));
}

void esp_zb_secur_link_key_exchange_required_set(bool strict)
{
    assert(locked || on_stack);
    required = strict;
}

esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *db)
{
    assert(strcmp(name, "zb_tclk") == 0);
    if (!has_nvs && mode == NVS_READONLY) return ESP_ERR_NVS_NOT_FOUND;
    *db = mode;
    return ESP_OK;
}

esp_err_t nvs_get_u64(nvs_handle_t db, const char *key, uint64_t *value)
{
    assert(db == NVS_READONLY && strcmp(key, "legacy_xpan") == 0);
    *value = saved;
    return read_error ? ESP_FAIL : ESP_OK;
}

esp_err_t nvs_set_u64(nvs_handle_t db, const char *key, uint64_t value)
{
    assert(db == NVS_READWRITE && strcmp(key, "legacy_xpan") == 0);
    staged = value;
    writes++;
    return write_error ? ESP_FAIL : ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t db)
{
    assert(db == NVS_READWRITE);
    if (commit_error) return ESP_FAIL;
    saved = staged;
    has_nvs = true;
    return ESP_OK;
}

void nvs_close(nvs_handle_t db) { (void)db; }

static void check(bool legacy)
{
    assert(!locked && required == !legacy && tclk_policy_legacy() == legacy);
}

static void restore(bool force_strict)
{
    on_stack = true;
    tclk_policy_restore(force_strict);
    on_stack = false;
}

int main(void)
{
    restore(false);
    check(false);
    assert(!tclk_policy_storage_error() && !writes);
    assert(tclk_policy_set(true) == ESP_ERR_INVALID_STATE);
    ready = true;
    busy = true;
    assert(tclk_policy_set(true) == ESP_ERR_TIMEOUT);
    busy = false;
    local_open = true;
    assert(tclk_policy_set(true) == ESP_ERR_INVALID_STATE);
    local_open = false;
    tclk_policy_join_signal(true);
    assert(tclk_policy_set(true) == ESP_ERR_INVALID_STATE);
    tclk_policy_join_signal(false);
    assert(!writes);
    check(false);

    assert(tclk_policy_set(true) == ESP_OK && saved == xpan);
    check(true);
    tclk_policy_join_signal(true);
    tclk_policy_join_signal(false);
    check(true);
    restore(true);
    check(false);
    assert(saved == xpan);
    restore(false);
    check(true);
    xpan++;
    restore(false);
    check(false);
    xpan--;
    read_error = true;
    restore(false);
    check(false);
    assert(tclk_policy_storage_error());
    read_error = false;
    restore(false);
    check(true);
    assert(!tclk_policy_storage_error());

    commit_error = true;
    assert(tclk_policy_set(false) == ESP_FAIL && saved == xpan);
    assert(tclk_policy_storage_error());
    check(false);
    commit_error = false;
    assert(tclk_policy_set(false) == ESP_OK && saved == 0);
    assert(!tclk_policy_storage_error());
    write_error = true;
    assert(tclk_policy_set(true) == ESP_FAIL);
    check(false);
    write_error = false;
    assert(tclk_policy_set(true) == ESP_OK);
    on_stack = true;
    assert(tclk_policy_new_network() == ESP_OK && saved == 0);
    on_stack = false;
    restore(false);
    check(false);

    assert(tclk_policy_set(true) == ESP_OK);
    commit_error = true;
    assert(tclk_policy_prepare_reset() == ESP_FAIL);
    check(false);
    commit_error = false;
    assert(tclk_policy_prepare_reset() == ESP_OK && saved == 0);
    assert(tclk_policy_set(true) == ESP_ERR_INVALID_STATE);
    check(false);
    puts("TCLK: startup, scope, lock, join, persistence, I/O errors and reset OK");
}
