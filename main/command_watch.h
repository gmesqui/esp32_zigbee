#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int fd;
    uint32_t session;
    uint32_t msg_id;
} command_origin_t;

// One in-flight write per radio address/endpoint until observation or timeout.
uint32_t command_watch_start(uint64_t ieee, uint8_t ep, bool value, command_origin_t origin);
bool command_watch_dispatched(uint32_t ticket);
void command_watch_cancel(uint32_t ticket);
bool command_watch_observe(uint64_t ieee, uint8_t ep, uint16_t cluster, uint16_t attr, uint8_t type,
                           const void *value);
bool command_watch_result(command_origin_t *origin, bool *applied);
