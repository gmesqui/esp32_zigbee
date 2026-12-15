#pragma once
#include <stdbool.h>
#include "esp_http_server.h"

bool gateway_confirms_action(httpd_req_t *req, const char *action);
