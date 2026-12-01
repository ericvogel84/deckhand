#include "ha_session.h"

#include <string.h>

#include "ha_ws.h"

/* Copy at most dst_size-1 characters and always NUL-terminate. */
static void copy_truncated(char *dst, size_t dst_size, const char *src)
{
    size_t len = strlen(src);

    if (len >= dst_size) {
        len = dst_size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static bool contains_entity(const ha_session_t *s, const char *entity_id)
{
    for (size_t i = 0; i < s->count; i++) {
        if (strcmp(s->entity_ids[i], entity_id) == 0) {
            return true;
        }
    }
    return false;
}

static void clear_calls(ha_session_t *s)
{
    memset(s->calls, 0, sizeof s->calls);
}

int ha_session_init(ha_session_t *s, const char *const *entity_ids, size_t count)
{
    if (s == NULL || entity_ids == NULL || count == 0) {
        return -1;
    }
    for (size_t i = 0; i < count; i++) {
        if (!ha_valid_entity_id(entity_ids[i]) ||
            strlen(entity_ids[i]) >= CFG_ENTITY_MAX) {
            return -1;
        }
    }

    memset(s, 0, sizeof *s);
    s->phase = HA_SESSION_CONNECTING;
    s->next_id = 1;

    for (size_t i = 0; i < count; i++) {
        if (contains_entity(s, entity_ids[i])) {
            continue;
        }
        if (s->count >= HA_SESSION_MAX_ENTITIES) {
            return -1;
        }
        copy_truncated(s->entity_ids[s->count], CFG_ENTITY_MAX, entity_ids[i]);
        s->count++;
    }
    return 0;
}

void ha_session_connected(ha_session_t *s)
{
    if (s == NULL) {
        return;
    }

    s->next_id = 1;
    s->subscribe_id = 0;
    clear_calls(s);
    memset(s->touched, 0, sizeof s->touched);

    if (s->phase != HA_SESSION_AUTH_FAILED) {
        s->phase = HA_SESSION_CONNECTING;
    }
}

static ha_state_t *touch_state(void *ctx, const char *entity_id)
{
    ha_session_t *s = ctx;

    for (size_t i = 0; i < s->count; i++) {
        if (strcmp(s->entity_ids[i], entity_id) == 0) {
            s->touched[i] = true;
            return &s->states[i];
        }
    }
    return NULL;
}

static bool any_touched(const ha_session_t *s)
{
    for (size_t i = 0; i < s->count; i++) {
        if (s->touched[i]) {
            return true;
        }
    }
    return false;
}

static ha_session_call_t *find_call(ha_session_t *s, int id)
{
    for (size_t i = 0; i < HA_SESSION_MAX_CALLS; i++) {
        if (s->calls[i].active && s->calls[i].id == id) {
            return &s->calls[i];
        }
    }
    return NULL;
}

static ha_session_call_t *call_slot(ha_session_t *s)
{
    ha_session_call_t *oldest = NULL;

    for (size_t i = 0; i < HA_SESSION_MAX_CALLS; i++) {
        if (!s->calls[i].active) {
            return &s->calls[i];
        }
        if (oldest == NULL || s->calls[i].id < oldest->id) {
            oldest = &s->calls[i];
        }
    }
    return oldest;
}

static int reply_auth(const char *token, char *out, size_t out_size, ha_session_out_t *res)
{
    if (ha_ws_auth_msg(token, out, out_size) < 0) {
        return -1;
    }
    res->send = true;
    return 0;
}

static int reply_subscribe(ha_session_t *s, char *out, size_t out_size, ha_session_out_t *res)
{
    const int id = s->next_id;
    const char *ids[HA_SESSION_MAX_ENTITIES];

    for (size_t i = 0; i < s->count; i++) {
        ids[i] = s->entity_ids[i];
    }

    if (ha_ws_subscribe_msg(id, ids, s->count, out, out_size) < 0) {
        return -1;
    }
    s->subscribe_id = id;
    s->next_id = id + 1;
    res->send = true;
    return 0;
}

static int handle_result(ha_session_t *s, const ha_ws_msg_t *msg, ha_session_out_t *res)
{
    if (s->subscribe_id != 0 && msg->id == s->subscribe_id &&
        s->phase != HA_SESSION_LIVE) {
        s->subscribe_id = 0;
        if (msg->success) {
            s->phase = HA_SESSION_LIVE;
            res->went_live = true;
        } else {
            res->disconnect = true;
            copy_truncated(res->error, sizeof res->error, msg->error);
        }
        return 0;
    }

    ha_session_call_t *call = find_call(s, msg->id);
    if (call == NULL) {
        return 0;
    }

    res->call_done = true;
    res->call_ok = msg->success;
    res->call_key = call->key;
    res->call_sent_ms = call->sent_ms;
    if (!msg->success) {
        copy_truncated(res->error, sizeof res->error, msg->error);
    }
    call->active = false;
    return 0;
}

static void handle_event(ha_session_t *s, const char *json, size_t len, ha_session_out_t *res)
{
    memset(s->touched, 0, sizeof s->touched);
    ha_ws_apply_event(json, len, touch_state, s);
    res->states_changed = any_touched(s);
}

int ha_session_on_message(ha_session_t *s, const char *token, const char *json, size_t len,
                          char *out, size_t out_size, ha_session_out_t *res)
{
    ha_ws_msg_t msg;

    if (res == NULL) {
        return -1;
    }
    memset(res, 0, sizeof *res);

    if (s == NULL || token == NULL || json == NULL || out == NULL || len == 0) {
        return -1;
    }
    if (s->phase == HA_SESSION_AUTH_FAILED) {
        return 0;
    }
    if (ha_ws_parse(json, len, &msg) < 0) {
        return -1;
    }

    switch (msg.type) {
    case HA_WS_AUTH_REQUIRED:
        return reply_auth(token, out, out_size, res);
    case HA_WS_AUTH_OK:
        return reply_subscribe(s, out, out_size, res);
    case HA_WS_AUTH_INVALID:
        s->phase = HA_SESSION_AUTH_FAILED;
        res->auth_failed = true;
        copy_truncated(res->error, sizeof res->error, msg.error);
        return 0;
    case HA_WS_RESULT:
        return handle_result(s, &msg, res);
    case HA_WS_EVENT:
        handle_event(s, json, len, res);
        return 0;
    case HA_WS_PONG:
    case HA_WS_OTHER:
    default:
        return 0;
    }
}

int ha_session_call(ha_session_t *s, uint8_t key, const char *domain, const char *service,
                    const char *entity_id, uint32_t now_ms, char *out, size_t out_size)
{
    if (s == NULL || s->phase != HA_SESSION_LIVE) {
        return -1;
    }

    const int id = s->next_id;
    const int written =
        ha_ws_call_msg(id, domain, service, entity_id, out, out_size);
    if (written < 0) {
        return -1;
    }

    s->next_id = id + 1;

    ha_session_call_t *call = call_slot(s);
    if (call != NULL) {
        call->active = true;
        call->id = id;
        call->key = key;
        call->sent_ms = now_ms;
    }
    return written;
}

bool ha_session_live(const ha_session_t *s)
{
    return s != NULL && s->phase == HA_SESSION_LIVE;
}

bool ha_session_auth_failed(const ha_session_t *s)
{
    return s != NULL && s->phase == HA_SESSION_AUTH_FAILED;
}
