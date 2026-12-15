#include "gateway_access.h"
#include <string.h>

bool gateway_confirms_action(httpd_req_t *req, const char *action)
{
    char confirmed[32];
    return strlen(action) < sizeof(confirmed) &&
           httpd_req_get_hdr_value_len(req, "X-Confirm-Action") == strlen(action) &&
           httpd_req_get_hdr_value_str(req, "X-Confirm-Action", confirmed, sizeof(confirmed)) == ESP_OK &&
           strcmp(confirmed, action) == 0;
}
