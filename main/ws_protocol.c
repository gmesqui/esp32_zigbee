#include "device_endpoint.h"
#include "gateway_access.h"
#include "esp_app_desc.h"
#include "ws_protocol.h"

#include "client_actions.h"
#include "ws_transport.h"
#include "device_manager.h"
#include "utils.h"
#include "ws_client_session.h"
#include "ws_model.h"

#include <cJSON.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    WS_RX_OK = 0,
    WS_RX_MALFORMED,
    WS_RX_UNSUPPORTED_PROTOCOL,
    WS_RX_UNSUPPORTED_COMMAND,
    WS_RX_UNKNOWN_DEVICE,
    WS_RX_BUSY,
    WS_RX_INTERNAL_ERROR,
} ws_rx_status_t;

typedef struct {
    const char *type;
    uint32_t msg_id;
    bool require_ack;
    cJSON *data;
} ws_incoming_msg_t;

typedef void (*ws_device_item_writer_t)(char **p, char *end, const device_record_t *dev,
                                        uint8_t logical);

static uint32_t next_msg_id(void)
{
    return ws_client_session_next_msg_id();
}

static uint32_t protocol_ts(void)
{
    return utils_uptime_ms() / 1000u;
}

static void append_envelope_start(char **p, char *end, const char *type,
                                  uint32_t msg_id, uint32_t reply_to)
{
    ws_json_append(p, end, "{\"type\":");
    ws_json_append_string(p, end, type);
    ws_json_append(p, end, ",\"msg_id\":%lu", (unsigned long)msg_id);
    if (reply_to != 0) {
        ws_json_append(p, end, ",\"reply_to\":%lu", (unsigned long)reply_to);
    }
    ws_json_append(p, end, ",\"ts\":%lu,\"data\":", (unsigned long)protocol_ts());
}

static bool send_text(ws_protocol_send_fn_t send_fn, void *ctx, char *buf)
{
    if (!send_fn || !buf || buf[0] == '\0') {
        return false;
    }

    char type[24] = "?";
    const char *type_pos = strstr(buf, "\"type\":\"");
    if (type_pos) {
        type_pos += strlen("\"type\":\"");
        const char *type_end = strchr(type_pos, '"');
        if (type_end) {
            size_t len = (size_t)(type_end - type_pos);
            if (len >= sizeof(type)) {
                len = sizeof(type) - 1u;
            }
            memcpy(type, type_pos, len);
            type[len] = '\0';
        }
    }
    ZB_LOG("WS TX type=%s bytes=%u", type, (unsigned)strlen(buf));
    return send_fn(buf, ctx);
}

static const char *rx_status_code(ws_rx_status_t status)
{
    switch (status) {
        case WS_RX_OK:
            return NULL;
        case WS_RX_MALFORMED:
            return "malformed_message";
        case WS_RX_UNSUPPORTED_PROTOCOL:
            return "unsupported_protocol_version";
        case WS_RX_UNSUPPORTED_COMMAND:
            return "unsupported_command";
        case WS_RX_UNKNOWN_DEVICE:
            return "unknown_device";
        case WS_RX_BUSY:
            return "busy";
        case WS_RX_INTERNAL_ERROR:
        default:
            return "internal_error";
    }
}

static const char *action_error_code(client_action_result_t result)
{
    switch (result) {
        case CLIENT_ACTION_OK:
            return NULL;
        case CLIENT_ACTION_INVALID_ARG:
            return "malformed_message";
        case CLIENT_ACTION_DEVICE_NOT_FOUND:
            return "unknown_device";
        case CLIENT_ACTION_UNSUPPORTED:
            return "unsupported_command";
        case CLIENT_ACTION_BUSY:
            return "busy";
        default:
            return "internal_error";
    }
}

static ws_rx_status_t action_to_rx_status(client_action_result_t result)
{
    switch (result) {
        case CLIENT_ACTION_OK:
            return WS_RX_OK;
        case CLIENT_ACTION_INVALID_ARG:
            return WS_RX_MALFORMED;
        case CLIENT_ACTION_DEVICE_NOT_FOUND:
            return WS_RX_UNKNOWN_DEVICE;
        case CLIENT_ACTION_UNSUPPORTED:
            return WS_RX_UNSUPPORTED_COMMAND;
        case CLIENT_ACTION_BUSY:
            return WS_RX_BUSY;
        default:
            return WS_RX_INTERNAL_ERROR;
    }
}

// Keep the event queue small. Snapshot frames bypass that queue and use one
// heap buffer while a single logical device is serialized.
static bool emit_device_stream(const char *type, uint32_t generation, ws_protocol_send_fn_t send_fn,
                               void *ctx, ws_device_item_writer_t write_item)
{
    char *frame = malloc(WS_STREAM_FRAME_MAX);
    if (!frame)
        return false;
    uint32_t index = 0;
    bool ok = true;
    for (unsigned slot = 0; ok && slot <= MAX_DEVICES; ++slot) {
        for (unsigned entry = 0; ok && entry <= MAX_ENDPOINTS; ++entry) {
            uint8_t logical = 0;
            bool final = slot == MAX_DEVICES;
            dm_lock();
            const device_record_t *dev = final ? NULL : dm_get_by_index(slot);
            if (!final && (!dev || entry > dev->endpoint_count)) {
                dm_unlock();
                break;
            }
            if (!final && entry) {
                logical = dev->endpoints[entry - 1].endpoint_id;
                if (!device_extra_endpoint(dev, logical)) {
                    dm_unlock();
                    continue;
                }
            }
            char *p = frame, *end = frame + WS_STREAM_FRAME_MAX;
            append_envelope_start(&p, end, type, next_msg_id(), 0);
            ws_json_append(&p, end,
                           "{\"stream_id\":\"%s-%lu\",\"generation\":%lu,\"index\":%lu,\"final\":%"
                           "s,\"devices\":[",
                           type, (unsigned long)generation, (unsigned long)generation,
                           (unsigned long)index, final ? "true" : "false");
            if (dev) {
                char *item = p;
                write_item(&p, end - 4, dev, logical);
                if (p >= end - 4 && write_item == ws_model_append_inventory_device) {
                    // Large diagnostics remain available in /api/status. Keep
                    // identity, capabilities and names in every subscription.
                    p = item;
                    ws_model_append_compact_inventory(&p, end - 4, dev, logical);
                }
                if (p >= end - 4) {
                    dm_unlock();
                    ok = false;
                    break;
                }
            }
            ws_json_append(&p, end, "]}}");
            dm_unlock();
            if (p >= end || !send_text(send_fn, ctx, frame)) {
                ok = false;
                break;
            }
            ++index;
            if (final)
                break;
        }
    }
    free(frame);
    return ok;
}

bool ws_protocol_send_hello_ack(ws_protocol_send_fn_t send_fn, void *ctx, uint32_t reply_to,
                                uint32_t session_id)
{
    char buf[WS_PROTOCOL_MAX_MESSAGE] = {0};
    char *p = buf, *end = buf + sizeof(buf);
    append_envelope_start(&p, end, "hello_ack", next_msg_id(), reply_to);
    ws_json_append(
        &p, end, "{\"protocol_version\":%d,\"server\":\"esp32-zigbee-gateway\",\"server_version\":",
        WS_PROTOCOL_VERSION);
    ws_json_append_string(&p, end, esp_app_get_description()->version);
    ws_json_append(&p, end,
                   ",\"gateway_id\":\"esp32-zigbee\",\"session_id\":\"%08lX\","
                   "\"features\":[\"inventory_stream\",\"state_stream\",\"commands\",\"ack\","
                   "\"observed_commands\",\"endpoint_ids\",\"operator_token\",\"ws_authorize\"]}}",
                   (unsigned long)session_id);
    return send_text(send_fn, ctx, buf);
}

bool ws_protocol_send_inventory_stream(ws_protocol_send_fn_t send_fn, void *ctx)
{
    return emit_device_stream("inventory_chunk", next_msg_id(), send_fn, ctx,
                              ws_model_append_inventory_device);
}

bool ws_protocol_send_state_stream(ws_protocol_send_fn_t send_fn, void *ctx)
{
    return emit_device_stream("state_chunk", next_msg_id(), send_fn, ctx,
                              ws_model_append_state_device);
}

bool ws_protocol_send_snapshot(ws_protocol_send_fn_t send_fn, void *ctx)
{
    uint32_t generation = next_msg_id() & 0x7fffffffu;
    return emit_device_stream("inventory_chunk", generation, send_fn, ctx,
                              ws_model_append_inventory_device) &&
           emit_device_stream("state_chunk", generation, send_fn, ctx,
                              ws_model_append_state_device);
}

bool ws_protocol_send_bootstrap(ws_protocol_send_fn_t send_fn, void *ctx, uint32_t session_id)
{
    ZB_LOG("WS autonomous sync: sending hello_ack");
    bool ok = ws_protocol_send_hello_ack(send_fn, ctx, 0, session_id);

    ok = ok && ws_protocol_send_snapshot(send_fn, ctx);
    return ok;
}

bool ws_protocol_send_zigbee_event(ws_protocol_send_fn_t send_fn, void *ctx,
                                   const zb_event_t *evt)
{
    char buf[WS_PROTOCOL_MAX_MESSAGE];
    char *p = buf;
    char *end = buf + sizeof(buf);
    const char *type = "event";

    if (!evt) {
        return false;
    }

    if (evt->type == ZB_EVT_DEVICE_JOINED) {
        type = "device_joined";
    } else if (evt->type == ZB_EVT_DEVICE_LEAVE) {
        type = "device_left";
    } else if (evt->type == ZB_EVT_DEVICE_UPDATED) {
        type = "device_updated";
    } else if (evt->type == ZB_EVT_INTERVIEW) {
        type = "device_updated";
    } else if (evt->type == ZB_EVT_ATTR_CHANGED) {
        type = "event";
    }

    buf[0] = '\0';
    append_envelope_start(&p, end, type, next_msg_id(), 0);
    ws_json_append(&p, end, "{");
    if (evt->ieee != 0) {
        ws_json_append(&p, end, "\"device_id\":");
        uint8_t logical = 0;
        if (evt->type == ZB_EVT_ATTR_CHANGED) {
            const device_record_t *dev = dm_find_by_ieee(evt->ieee);
            logical = device_cluster_endpoint(dev, evt->cluster_id, evt->endpoint);
        }
        ws_model_append_logical_id(&p, end, evt->ieee, logical);
    } else {
        ws_json_append(&p, end, "\"device_id\":null");
    }

    switch (evt->type) {
        case ZB_EVT_ATTR_CHANGED:
            ws_json_append(&p, end, ",\"changes\":");
            ws_model_append_event_change(&p, end, evt);
            break;
        case ZB_EVT_AVAILABILITY:
            ws_json_append(&p, end,
                           ",\"changes\":{\"reachable\":{\"value\":%s,"
                           "\"ts\":%lu,\"quality\":\"valid\"}}",
                           evt->online ? "true" : "false",
                           (unsigned long)protocol_ts());
            break;
        case ZB_EVT_PERMIT_JOIN:
            ws_json_append(&p, end,
                           ",\"event\":\"permit_join\",\"value\":%s,"
                           "\"duration\":%u",
                           evt->permit_join_duration > 0 ? "true" : "false",
                           evt->permit_join_duration);
            break;
        case ZB_EVT_INTERVIEW:
            ws_json_append(&p, end, ",\"status\":");
            ws_json_append_string(&p, end,
                                  evt->interview_status ? evt->interview_status
                                                        : "unknown");
            break;
        default:
            ws_json_append(&p, end, ",\"name\":");
            ws_json_append_string(&p, end, evt->friendly_name);
            break;
    }
    ws_json_append(&p, end, "}}");
    return send_text(send_fn, ctx, buf);
}

bool ws_protocol_send_capture_gap(ws_protocol_send_fn_t send_fn, void *ctx, uint32_t elapsed_ms)
{
    char buf[192] = {0};
    char *p = buf, *end = buf + sizeof(buf);
    append_envelope_start(&p, end, "event", next_msg_id(), 0);
    ws_json_append(&p, end, "{\"device_id\":null,\"event\":\"capture_gap\",\"elapsed_ms\":%lu}}",
                   (unsigned long)elapsed_ms);
    return send_text(send_fn, ctx, buf);
}

bool ws_protocol_send_cmd_result(ws_protocol_send_fn_t send_fn, void *ctx,
                                 uint32_t reply_to, const char *status,
                                 bool applied, const char *error_code)
{
    char buf[WS_PROTOCOL_MAX_MESSAGE];
    char *p = buf;
    char *end = buf + sizeof(buf);

    buf[0] = '\0';
    append_envelope_start(&p, end, "cmd_result", next_msg_id(), reply_to);
    ws_json_append(&p, end, "{\"status\":");
    ws_json_append_string(&p, end, status ? status : "error");
    ws_json_append(&p, end, ",\"applied\":%s", applied ? "true" : "false");
    if (applied)
        ws_json_append(&p, end, ",\"confirmed\":true");
    if (error_code && error_code[0]) {
        ws_json_append(&p, end, ",\"error\":");
        ws_json_append_string(&p, end, error_code);
    }
    ws_json_append(&p, end, "}}");
    return send_text(send_fn, ctx, buf);
}

bool ws_protocol_send_error(ws_protocol_send_fn_t send_fn, void *ctx,
                            uint32_t reply_to, const char *code,
                            const char *message)
{
    char buf[WS_PROTOCOL_MAX_MESSAGE];
    char *p = buf;
    char *end = buf + sizeof(buf);

    buf[0] = '\0';
    append_envelope_start(&p, end, "error", next_msg_id(), reply_to);
    ws_json_append(&p, end, "{\"code\":");
    ws_json_append_string(&p, end, code ? code : "internal_error");
    ws_json_append(&p, end, ",\"message\":");
    ws_json_append_string(&p, end, message ? message : "Internal error");
    ws_json_append(&p, end, "}}");
    ZB_LOG("WS protocol error reply_to=%lu code=%s",
           (unsigned long)reply_to, code ? code : "internal_error");
    return send_text(send_fn, ctx, buf);
}

static void send_ack(ws_protocol_send_fn_t send_fn, void *ctx, uint32_t reply_to)
{
    char buf[WS_PROTOCOL_MAX_MESSAGE];
    char *p = buf;
    char *end = buf + sizeof(buf);

    buf[0] = '\0';
    append_envelope_start(&p, end, "ack", next_msg_id(), reply_to);
    ws_json_append(&p, end, "{\"status\":\"ok\"}}");
    send_text(send_fn, ctx, buf);
}

static void send_pong(ws_protocol_send_fn_t send_fn, void *ctx, uint32_t reply_to)
{
    char buf[WS_PROTOCOL_MAX_MESSAGE];
    char *p = buf;
    char *end = buf + sizeof(buf);

    buf[0] = '\0';
    append_envelope_start(&p, end, "pong", next_msg_id(), reply_to);
    ws_json_append(&p, end, "{}}");
    send_text(send_fn, ctx, buf);
}

static bool validate_incoming_message(cJSON *root, ws_incoming_msg_t *out)
{
    if (!root || !out || !cJSON_IsObject(root)) {
        return false;
    }

    cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    cJSON *msg_id = cJSON_GetObjectItemCaseSensitive(root, "msg_id");
    cJSON *require_ack = cJSON_GetObjectItemCaseSensitive(root, "require_ack");
    cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");

    if (!cJSON_IsString(type) || !type->valuestring ||
        !cJSON_IsNumber(msg_id) || msg_id->valuedouble < 1 ||
        !cJSON_IsObject(data)) {
        return false;
    }

    out->type = type->valuestring;
    out->msg_id = (uint32_t)msg_id->valuedouble;
    out->require_ack = cJSON_IsTrue(require_ack);
    out->data = data;
    return true;
}

static ws_rx_status_t validate_hello_data(cJSON *data)
{
    cJSON *protocol_version = cJSON_GetObjectItemCaseSensitive(data,
                                                               "protocol_version");
    if (protocol_version) {
        if (!cJSON_IsNumber(protocol_version)) {
            return WS_RX_MALFORMED;
        }
        if (protocol_version->valueint != WS_PROTOCOL_VERSION) {
            return WS_RX_UNSUPPORTED_PROTOCOL;
        }
    }
    return WS_RX_OK;
}

static ws_rx_status_t execute_cmd_data(cJSON *data, command_origin_t origin,
                                       client_action_result_t *action_out)
{
    cJSON *device_id = cJSON_GetObjectItemCaseSensitive(data, "device_id");
    cJSON *command = cJSON_GetObjectItemCaseSensitive(data, "command");
    cJSON *cluster = cJSON_GetObjectItemCaseSensitive(data, "cluster");
    cJSON *params = cJSON_GetObjectItemCaseSensitive(data, "params");

    if (action_out) {
        *action_out = CLIENT_ACTION_INVALID_ARG;
    }

    if (!cJSON_IsString(device_id) || !device_id->valuestring ||
        !cJSON_IsString(command) || !command->valuestring ||
        !cJSON_IsString(cluster) || !cluster->valuestring ||
        !cJSON_IsObject(params)) {
        return WS_RX_MALFORMED;
    }

    if (strcmp(command->valuestring, "set") == 0) {
        if (strcmp(cluster->valuestring, "onoff") == 0) {
            cJSON *state = cJSON_GetObjectItemCaseSensitive(params, "state");
            if (!cJSON_IsBool(state)) {
                return WS_RX_MALFORMED;
            }
            client_action_result_t result =
                client_actions_set_observed(device_id->valuestring, cJSON_IsTrue(state), origin);
            if (action_out) {
                *action_out = result;
            }
            return action_to_rx_status(result);
        }
    }

    if (strcmp(command->valuestring, "get") == 0) {
        const char *attr_name = NULL;
        cJSON *name = cJSON_GetObjectItemCaseSensitive(params, "name");

        if (cJSON_IsString(name) && name->valuestring) {
            attr_name = name->valuestring;
        } else if (strcmp(cluster->valuestring, "onoff") == 0) {
            attr_name = "state";
        }

        if (attr_name) {
            client_action_result_t result =
                client_actions_read_named_attribute(device_id->valuestring,
                                                    attr_name, 0);
            if (action_out) {
                *action_out = result;
            }
            return action_to_rx_status(result);
        }
    }

    return WS_RX_UNSUPPORTED_COMMAND;
}

void ws_protocol_handle_text(const char *payload, ws_protocol_send_fn_t send_fn, void *ctx)
{
    ws_protocol_receive(payload, send_fn, ctx, NULL);
}

void ws_protocol_receive(const char *payload, ws_protocol_send_fn_t send_fn, void *ctx,
                         const ws_client_session_snapshot_t *session)
{
    if (!payload || payload[0] == '\0') {
        ws_protocol_send_error(send_fn, ctx, 0, "malformed_message",
                               "Empty WebSocket message");
        return;
    }

    size_t payload_len = strnlen(payload, WS_PROTOCOL_MAX_MESSAGE + 1u);
    if (payload_len > WS_PROTOCOL_MAX_MESSAGE) {
        ws_protocol_send_error(send_fn, ctx, 0, "malformed_message",
                               "Message exceeds protocol size limit");
        return;
    }

    cJSON *root = cJSON_ParseWithLength(payload, payload_len);
    if (!root || !cJSON_IsObject(root)) {
        if (root) {
            cJSON_Delete(root);
        }
        ws_protocol_send_error(send_fn, ctx, 0, "malformed_message",
                               "Invalid JSON object");
        return;
    }

    ws_incoming_msg_t msg = {0};
    if (!validate_incoming_message(root, &msg)) {
        cJSON *msg_id_item = cJSON_GetObjectItemCaseSensitive(root, "msg_id");
        uint32_t reply_to = cJSON_IsNumber(msg_id_item)
            ? (uint32_t)msg_id_item->valuedouble
            : 0;

        ws_protocol_send_error(send_fn, ctx, reply_to, "malformed_message",
                               "Missing or invalid common message fields");
        cJSON_Delete(root);
        return;
    }

    ZB_LOG("WS RX protocol type=%s msg_id=%lu bytes=%u",
           msg.type, (unsigned long)msg.msg_id, (unsigned)payload_len);

    if (msg.require_ack) {
        send_ack(send_fn, ctx, msg.msg_id);
    }

    if (strcmp(msg.type,"authorize") == 0) {
        const cJSON *credential = cJSON_GetObjectItemCaseSensitive(msg.data, "token");
        bool allowed = session && session->may_write;
        if (credential) {
            allowed = cJSON_IsString(credential) && gateway_token_matches(credential->valuestring);
            if (!session || !ws_client_session_set_access(session->sockfd,session->session_id,allowed))
                allowed = false;
        }
        char reply[192] = {0};
        char *p=reply, *end=reply+sizeof(reply);
        append_envelope_start(&p,end,"authorize_result",next_msg_id(),msg.msg_id);
        ws_json_append(&p,end,"{\"authorized\":%s}}",allowed?"true":"false");
        send_text(send_fn,ctx,reply);
    } else if (strcmp(msg.type, "hello") == 0) {
        ws_rx_status_t status = validate_hello_data(msg.data);
        if (status == WS_RX_OK) {
            ws_protocol_send_hello_ack(send_fn, ctx, msg.msg_id, session ? session->session_id : 0);
        } else {
            ws_protocol_send_error(send_fn, ctx, msg.msg_id,
                                   rx_status_code(status),
                                   "Unsupported or malformed hello message");
        }
    } else if (strcmp(msg.type, "ping") == 0) {
        send_pong(send_fn, ctx, msg.msg_id);
    } else if (strcmp(msg.type, "pong") == 0) {
        ZB_LOG("WS RX pong msg_id=%lu", (unsigned long)msg.msg_id);
    } else if (strcmp(msg.type, "ack") == 0) {
        ZB_LOG("WS RX ack msg_id=%lu", (unsigned long)msg.msg_id);
    } else if (strcmp(msg.type, "resync") == 0) {
        ZB_LOG("WS RX resync msg_id=%lu", (unsigned long)msg.msg_id);
        if (session)
            ws_transport_notify_inventory();
        else
            ws_protocol_send_snapshot(send_fn, ctx);
    } else if (strcmp(msg.type, "cmd") == 0) {
        client_action_result_t action_result = CLIENT_ACTION_INVALID_ARG;
        const cJSON *command = cJSON_GetObjectItemCaseSensitive(msg.data, "command");
        bool write = !cJSON_IsString(command) || strcmp(command->valuestring, "get") != 0;
        if (write && (!session || !session->may_write)) {
            ws_protocol_send_error(send_fn, ctx, msg.msg_id, "unauthorized",
                                   "Operator token required");
            cJSON_Delete(root);
            return;
        }
        command_origin_t origin = {.fd = session ? session->sockfd : -1,
                                   .session = session ? session->session_id : 0,
                                   .msg_id = msg.msg_id};
        ws_rx_status_t status = execute_cmd_data(msg.data, origin, &action_result);
        const char *error = status == WS_RX_OK ? NULL : action_error_code(action_result);
        if (status != WS_RX_OK && !error) {
            error = rx_status_code(status);
        }

        ZB_LOG("WS RX cmd msg_id=%lu status=%s",
               (unsigned long)msg.msg_id, status == WS_RX_OK ? "ok" : error);
        if (status != WS_RX_OK || !write)
            ws_protocol_send_cmd_result(send_fn, ctx, msg.msg_id,
                                        status == WS_RX_OK ? "accepted" : "error", false, error);
    } else if (strcmp(msg.type, "error") == 0) {
        ZB_LOG("WS RX peer error msg_id=%lu", (unsigned long)msg.msg_id);
    } else {
        ws_protocol_send_error(send_fn, ctx, msg.msg_id,
                               "unsupported_command",
                               "Unsupported message type");
    }

    cJSON_Delete(root);
}
