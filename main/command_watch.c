#include "command_watch.h"
#include "diagnostic_journal.h"
#include "freertos/FreeRTOS.h"
#include "esp_timer.h"

typedef struct {
    uint32_t ticket;
    uint64_t ieee;
    uint8_t ep;
    bool expected, dispatched, observed;
    int64_t expires;
    command_origin_t origin;
} watch_t;
static watch_t watches[8];
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t serial;

uint32_t command_watch_start(uint64_t ieee, uint8_t ep, bool value, command_origin_t origin)
{
    watch_t *slot = NULL;
    int64_t expires = esp_timer_get_time() + 4500000;
    portENTER_CRITICAL(&lock);
    for (unsigned i = 0; i < sizeof(watches) / sizeof(*watches); ++i) {
        watch_t *w = &watches[i];
        if (w->ticket && w->ieee == ieee && w->ep == ep) {
            slot = NULL;
            break;
        }
        if (!w->ticket && !slot)
            slot = w;
    }
    uint32_t ticket = 0;
    if (slot) {
        if (++serial == 0)
            ++serial;
        ticket = serial;
        *slot = (watch_t){.ticket = ticket,
                          .ieee = ieee,
                          .ep = ep,
                          .expected = value,
                          .expires = expires,
                          .origin = origin};
    }
    portEXIT_CRITICAL(&lock);
    return ticket;
}

bool command_watch_dispatched(uint32_t ticket)
{
    bool valid = false;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    for (unsigned i = 0; i < sizeof(watches) / sizeof(*watches); ++i)
        if (watches[i].ticket == ticket && now < watches[i].expires)
            valid = watches[i].dispatched = true;
    portEXIT_CRITICAL(&lock);
    return valid;
}

void command_watch_cancel(uint32_t ticket)
{
    portENTER_CRITICAL(&lock);
    for (unsigned i = 0; i < sizeof(watches) / sizeof(*watches); ++i)
        if (watches[i].ticket == ticket)
            watches[i].ticket = 0;
    portEXIT_CRITICAL(&lock);
}

bool command_watch_observe(uint64_t ieee, uint8_t ep, uint16_t cluster, uint16_t attr, uint8_t type,
                           const void *value)
{
    if (cluster != 6 || attr != 0 || type != 0x10 || !value)
        return false;
    bool newly_observed = false;
    uint8_t raw = *(const uint8_t *)value;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    for (unsigned i = 0; i < sizeof(watches) / sizeof(*watches); ++i) {
        watch_t *w = &watches[i];
        if (w->ticket && w->dispatched && w->ieee == ieee && w->ep == ep &&
            raw == (uint8_t)w->expected && now < w->expires && !w->observed) {
            w->observed = newly_observed = true;
        }
    }
    portEXIT_CRITICAL(&lock);
    return newly_observed;
}

bool command_watch_result(command_origin_t *origin, bool *applied)
{
    int64_t now = esp_timer_get_time();
    bool found = false;
    watch_t completed = {0};
    portENTER_CRITICAL(&lock);
    for (unsigned i = 0; i < sizeof(watches) / sizeof(*watches); ++i) {
        watch_t *w = &watches[i];
        if (w->ticket && (w->observed || now >= w->expires)) {
            completed = *w;
            *origin = w->origin;
            *applied = w->observed;
            w->ticket = 0;
            found = true;
            break;
        }
    }
    portEXIT_CRITICAL(&lock);
    if (found)
        diagnostic_journal_record(completed.observed ? DJ_COMMAND_OBSERVED : DJ_COMMAND_TIMEOUT,
                                  completed.ieee, 0xffff, completed.ticket,
                                  ((uint32_t)completed.ep << 8) | (completed.dispatched ? 1u : 0u));
    return found;
}
