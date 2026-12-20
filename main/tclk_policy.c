#include "tclk_policy.h"
#include "button_handler.h"
#include "zigbee_core.h"
#include "utils.h"
#include "esp_zigbee_core.h"
#include "esp_zigbee_secur.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

// The value is the extended PAN for which legacy admission was explicitly
// approved. Zero, an absent entry or an unreadable entry means strict.
#define POLICY_NS "zb_tclk"
#define POLICY_KEY "legacy_xpan"

static atomic_bool legacy_active;
static atomic_bool storage_error;
static bool reset_pending;
static bool join_open;  // Zigbee task or esp_zb_lock only

static uint64_t current_xpan(void)
{
    esp_zb_ieee_addr_t addr = {0};
    uint64_t xpan;
    esp_zb_get_extended_pan_id(addr);
    memcpy(&xpan, addr, sizeof(xpan));
    return xpan;
}

static void apply_policy(bool legacy)
{
    esp_zb_secur_link_key_exchange_required_set(!legacy);
    atomic_store(&legacy_active, legacy);
    ZB_LOG("TCLK policy=%s scope=network", legacy ? "legacy" : "strict");
}

static esp_err_t read_saved(uint64_t *saved)
{
    nvs_handle_t db;
    esp_err_t err = nvs_open(POLICY_NS, NVS_READONLY, &db);
    if (err == ESP_OK) {
        err = nvs_get_u64(db, POLICY_KEY, saved);
        nvs_close(db);
    }
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        *saved = 0;
        return ESP_OK;
    }
    return err;
}

static esp_err_t persist(uint64_t value)
{
    nvs_handle_t db;
    esp_err_t err = nvs_open(POLICY_NS, NVS_READWRITE, &db);
    if (err == ESP_OK) {
        err = nvs_set_u64(db, POLICY_KEY, value);
        if (err == ESP_OK) err = nvs_commit(db);
        nvs_close(db);
    }
    atomic_store(&storage_error, err != ESP_OK);
    return err;
}

void tclk_policy_restore(bool force_strict)
{
    uint64_t saved = 0;
    uint64_t xpan = force_strict ? 0 : current_xpan();
    if (xpan && xpan != UINT64_MAX) {
        esp_err_t err = read_saved(&saved);
        atomic_store(&storage_error, err != ESP_OK);
        if (err != ESP_OK) {
            saved = 0;
            ZB_LOG("TCLK preference unavailable: %s", esp_err_to_name(err));
        }
    }
    apply_policy(saved && saved == xpan && !reset_pending);
}

// The coordinator may reuse its IEEE as the extended PAN after a reset.
// Invalidate approval only on explicit reset or a confirmed fresh formation.
esp_err_t tclk_policy_new_network(void)
{
    apply_policy(false);
    uint64_t saved = 0;
    if (read_saved(&saved) == ESP_OK && !saved) return ESP_OK;
    return persist(0);
}

esp_err_t tclk_policy_prepare_reset(void)
{
    if (!esp_zb_lock_acquire(pdMS_TO_TICKS(1000))) return ESP_ERR_TIMEOUT;
    esp_err_t err = tclk_policy_new_network();
    if (err == ESP_OK) reset_pending = true;
    esp_zb_lock_release();
    return err;
}

bool tclk_policy_storage_error(void)
{
    return atomic_load(&storage_error);
}

void tclk_policy_join_signal(bool open)
{
    join_open = open;
}

bool tclk_policy_legacy(void)
{
    return atomic_load(&legacy_active);
}

esp_err_t tclk_policy_set(bool legacy)
{
    if (!zigbee_core_is_ready()) return ESP_ERR_INVALID_STATE;
    if (!esp_zb_lock_acquire(pdMS_TO_TICKS(1000))) return ESP_ERR_TIMEOUT;

    esp_err_t err = ESP_ERR_INVALID_STATE;
    uint64_t xpan = current_xpan();
    // Check both the local request and the stack's confirmation. This covers
    // the delay between requesting a close and receiving its CLOSED signal.
    if (!reset_pending && !join_open && !button_handler_permit_join_active() &&
        xpan && xpan != UINT64_MAX) {
        err = persist(legacy ? xpan : 0);
        // Never relax admission when persistence failed. An unsuccessful
        // change reports an error even if the runtime policy is now strict.
        apply_policy(err == ESP_OK && legacy);
    }
    esp_zb_lock_release();
    return err;
}
