#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Bounded diagnostic history. Producers never wait for flash or for the reader. */
#define DIAGNOSTIC_JOURNAL_CAPACITY 48

typedef enum {
    DJ_BOOT = 1, DJ_ANNOUNCE, DJ_UPDATE, DJ_LEAVE, DJ_UNAVAILABLE,
    DJ_PROBE, DJ_OFFLINE_TIMEOUT, DJ_TX_FAIL, DJ_COMMAND_TIMEOUT,
    DJ_COMMAND_OBSERVED, DJ_ONLINE, DJ_ADDRESS_CHANGE
} diagnostic_type_t;

typedef struct {
    uint64_t ieee;
    int64_t unix_seconds; /* 0 when clock is not synchronized */
    uint32_t uptime_ms;
    uint32_t boot_id;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t first_uptime_ms;
    uint32_t first_arg0;
    uint32_t first_arg1;
    uint32_t repeats; /* number of equivalent consecutive events */
    uint16_t nwk;
    uint16_t type;
} diagnostic_record_t;

typedef struct {
    uint32_t count;
    uint32_t dropped;
    uint32_t storage_errors;
    uint32_t overwritten;
    bool ready;
    diagnostic_record_t records[DIAGNOSTIC_JOURNAL_CAPACITY]; /* oldest first */
} diagnostic_snapshot_t;

/* Start once, after NVS init. Returns false if resources could not be allocated. */
bool diagnostic_journal_init(void);
/* Safe in tasks; never blocks. Queue overflow is counted. Not for ISR use. */
void diagnostic_journal_record(uint16_t type, uint64_t ieee, uint16_t nwk,
                               uint32_t arg0, uint32_t arg1);
/* Returns false if the snapshot lock is busy or journal has not started. */
bool diagnostic_journal_snapshot(diagnostic_snapshot_t *out);
