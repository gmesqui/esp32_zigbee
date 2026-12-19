#include "diagnostic_journal.h"
#include <stdatomic.h>
#include <string.h>
#include <time.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

#define JOURNAL_VERSION 1u
#define JOURNAL_FLUSH_MS 30000u
#define JOURNAL_QUEUE_LENGTH 32

typedef struct {
    uint32_t version;
    uint32_t count;
    uint32_t overwritten;
    uint32_t dropped;
    diagnostic_record_t records[DIAGNOSTIC_JOURNAL_CAPACITY];
} journal_blob_t;

static journal_blob_t history;
static QueueHandle_t queue;
static SemaphoreHandle_t lock;
static atomic_uint dropped;
static atomic_uint storage_errors;
static atomic_bool loaded;
static uint32_t boot_id;

static void journal_task(void *unused)
{
    (void)unused;
    nvs_handle_t nvs = 0;
    bool nvs_ok = false;
    static journal_blob_t saved;
    while (!atomic_load(&loaded)) {
        if (!nvs_ok) nvs_ok = nvs_open("diag_journal", NVS_READWRITE, &nvs) == ESP_OK;
        if (nvs_ok) {
            size_t size = sizeof(saved);
            esp_err_t err = nvs_get_blob(nvs, "history", &saved, &size);
            if (err == ESP_ERR_NVS_NOT_FOUND) {
                atomic_store(&loaded, true);
                break;
            }
            if (err == ESP_OK && size == sizeof(saved) && saved.version == JOURNAL_VERSION &&
                saved.count <= DIAGNOSTIC_JOURNAL_CAPACITY) {
                xSemaphoreTake(lock, portMAX_DELAY);
                history = saved;
                atomic_fetch_add(&dropped, saved.dropped);
                atomic_store(&loaded, true);
                xSemaphoreGive(lock);
                break;
            }
        }
        /* Never replace unreadable, malformed or newer history. Keep pending
         * events bounded in the queue while retrying. */
        atomic_fetch_add(&storage_errors, 1);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    /* In production this task runs once; retained for deterministic host tests. */
    if (!nvs_ok) nvs_ok = nvs_open("diag_journal", NVS_READWRITE, &nvs) == ESP_OK;
    bool dirty = false;
    int64_t last_flush = esp_timer_get_time();
    for (;;) {
        diagnostic_record_t item;
        if (xQueueReceive(queue, &item, pdMS_TO_TICKS(1000)) == pdTRUE) {
            xSemaphoreTake(lock, portMAX_DELAY);
            /* Coalesce matching bursts even when other devices interleave. */
            int match = -1;
            for (int i = (item.type == DJ_TX_FAIL || item.type == DJ_UNAVAILABLE ? (int)history.count - 1 : -1); i >= 0; --i) {
                diagnostic_record_t *r = &history.records[i];
                if (r->boot_id != item.boot_id) continue;
                bool same_ieee = item.ieee && r->ieee && item.ieee == r->ieee;
                bool same_nwk = item.nwk && item.nwk < 0xfff8 && item.nwk == r->nwk;
                if (!same_ieee && !same_nwk) continue;
                if (r->type != DJ_TX_FAIL && r->type != DJ_UNAVAILABLE) break;
                bool same_detail = item.type == DJ_TX_FAIL ? r->arg0 == item.arg0 :
                                   (r->arg1 & 7u) == (item.arg1 & 7u);
                if (r->type == item.type && r->ieee == item.ieee && r->nwk == item.nwk &&
                    same_detail && (uint32_t)(item.uptime_ms - r->uptime_ms) <= 60000) {
                    match = i;
                    break;
                }
            }
            if (match >= 0) {
                diagnostic_record_t old = history.records[match];
                item.repeats = old.repeats == UINT32_MAX ? UINT32_MAX : old.repeats + 1;
                item.first_uptime_ms = old.first_uptime_ms;
                item.first_arg0 = old.first_arg0;
                item.first_arg1 = old.first_arg1;
                memmove(&history.records[match], &history.records[match + 1],
                        (history.count - (uint32_t)match - 1) * sizeof(item));
                history.count--;
            } else {
                item.repeats = 1;
                item.first_uptime_ms = item.uptime_ms;
                item.first_arg0 = item.arg0;
                item.first_arg1 = item.arg1;
            }
            if (history.count == DIAGNOSTIC_JOURNAL_CAPACITY) {
                memmove(&history.records[0], &history.records[1],
                        sizeof(history.records[0]) * (DIAGNOSTIC_JOURNAL_CAPACITY - 1));
                history.count--;
                if (history.overwritten != UINT32_MAX) history.overwritten++;
            }
            history.records[history.count++] = item;
            history.version = JOURNAL_VERSION;
            xSemaphoreGive(lock);
            dirty = true;
        }
        int64_t now = esp_timer_get_time();
        if (dirty && now - last_flush >= (int64_t)JOURNAL_FLUSH_MS * 1000) {
            if (!nvs_ok) nvs_ok = nvs_open("diag_journal", NVS_READWRITE, &nvs) == ESP_OK;
            if (nvs_ok) {
                /* Only this task writes history. Readers only copy while locked. */
                history.dropped = atomic_load(&dropped);
                esp_err_t err = nvs_set_blob(nvs, "history", &history, sizeof(history));
                if (err == ESP_OK) err = nvs_commit(nvs);
                if (err == ESP_OK) dirty = false;
                else atomic_fetch_add(&storage_errors, 1);
            } else atomic_fetch_add(&storage_errors, 1);
            last_flush = now;
        }
    }
}

bool diagnostic_journal_init(void)
{
    if (queue) return false;
    lock = xSemaphoreCreateMutex();
    if (!lock) return false;
    queue = xQueueCreate(JOURNAL_QUEUE_LENGTH, sizeof(diagnostic_record_t));
    if (!queue) { vSemaphoreDelete(lock); lock = NULL; return false; }
    boot_id = esp_random();
    if (xTaskCreate(journal_task, "diag_journal", 6144, NULL, 3, NULL) != pdPASS) {
        vQueueDelete(queue); vSemaphoreDelete(lock); queue = NULL; lock = NULL;
        return false;
    }
    return true;
}

void diagnostic_journal_record(uint16_t type, uint64_t ieee, uint16_t nwk,
                               uint32_t arg0, uint32_t arg1)
{
    if (!queue) return;
    time_t now = time(NULL);
    diagnostic_record_t item = { .ieee = ieee, .unix_seconds = now >= 1704067200 ? now : 0,
        .uptime_ms = (uint32_t)(esp_timer_get_time() / 1000), .boot_id = boot_id,
        .arg0 = arg0, .arg1 = arg1, .nwk = nwk, .type = type };
    if (xQueueSend(queue, &item, 0) != pdTRUE) atomic_fetch_add(&dropped, 1);
}

bool diagnostic_journal_snapshot(diagnostic_snapshot_t *out)
{
    if (!out || !lock || xSemaphoreTake(lock, pdMS_TO_TICKS(50)) != pdTRUE) return false;
    out->count = history.count;
    out->overwritten = history.overwritten;
    out->ready = atomic_load(&loaded);
    memcpy(out->records, history.records, sizeof(history.records));
    out->dropped = atomic_load(&dropped);
    out->storage_errors = atomic_load(&storage_errors);
    xSemaphoreGive(lock);
    return true;
}
