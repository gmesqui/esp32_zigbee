#pragma once

#include <stdbool.h>
#include "esp_err.h"

// Zigbee task only. A factory-new network always starts strict.
void tclk_policy_restore(bool force_strict);
esp_err_t tclk_policy_new_network(void);
void tclk_policy_join_signal(bool open);

// True only when the coordinator was instructed to allow legacy admissions.
bool tclk_policy_legacy(void);
bool tclk_policy_storage_error(void);
esp_err_t tclk_policy_prepare_reset(void);

// Called by the HTTP task with no locks held. Does not open permit-join.
esp_err_t tclk_policy_set(bool legacy);
