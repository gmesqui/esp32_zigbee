#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_http_server.h"

typedef struct {
    bool active;
    bool may_write;
    httpd_handle_t server;
    int sockfd;
    uint32_t session_id;
    uint32_t next_msg_id;
    uint32_t generation;
} ws_client_session_snapshot_t;

static inline bool ws_client_session_is_target(const ws_client_session_snapshot_t *current,
                                              int fd, uint32_t session)
{
    return current->active && current->sockfd == fd && current->session_id == session;
}

#define WS_CLIENT_SESSION_MAX 4

void ws_client_session_init(void);
bool ws_client_session_open(httpd_handle_t server, int sockfd, bool may_write);
bool ws_client_session_set_access(int fd, uint32_t session, bool allow);
bool ws_client_session_get(int fd, ws_client_session_snapshot_t *out);
bool ws_client_session_close(int sockfd);
bool ws_client_session_is_active(void);
bool ws_client_session_matches(int sockfd);
uint32_t ws_client_session_next_msg_id(void);
uint32_t ws_client_session_generation(void);
void ws_client_session_snapshot(ws_client_session_snapshot_t *out);
size_t ws_client_session_collect(ws_client_session_snapshot_t *out,
                                 size_t out_len);
