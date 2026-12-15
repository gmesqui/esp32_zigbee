#pragma once
#include <stdbool.h>
#include "esp_http_server.h"

void gateway_access_init(void);
bool gateway_confirms_action(httpd_req_t *req, const char *action);
bool gateway_can_write(httpd_req_t *req);
bool gateway_password_configured(void);
bool gateway_password_setup_allowed(void);
bool gateway_password_set(const char *password);
bool gateway_password_matches(const char *password);
bool gateway_panel_authorized(httpd_req_t *req);
void gateway_session_start(httpd_req_t *req);
void gateway_session_end(httpd_req_t *req);
