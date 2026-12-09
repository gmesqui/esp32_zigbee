#pragma once
#include <stdbool.h>
#include "esp_http_server.h"

void gateway_access_init(void);
bool gateway_token_matches(const char *candidate);
bool gateway_confirms_action(httpd_req_t *req, const char *action);
bool gateway_can_write(httpd_req_t *req);
const char *gateway_physical_token(void);
