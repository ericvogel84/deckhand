#ifndef HA_API_H
#define HA_API_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HA_STATE_MAX 32
#define HA_UNIT_MAX  16
#define HA_DEVICE_CLASS_MAX 24
#define HA_TEMPERATURE_MAX 8
#define HA_PATH_MAX  128
#define HA_BODY_MAX  128
/* All sizes include the NUL terminator: a value may be at most MAX-1 characters. */

/* The parts of a Home Assistant state we show on a key. */
typedef struct {
    char state[HA_STATE_MAX];
    char unit[HA_UNIT_MAX];
    char device_class[HA_DEVICE_CLASS_MAX];
    char temperature[HA_TEMPERATURE_MAX];   /* weather: whole degrees, e.g. "-4"; "" when unknown */
} ha_state_t;

/*
 * Parse the body of GET /api/states/<entity_id>.
 *
 * json is len bytes and need not be NUL-terminated. The top-level "state"
 * string is copied to out->state; attributes.unit_of_measurement is copied to
 * out->unit and attributes.device_class to out->device_class when they are
 * present and strings, otherwise those fields are "". attributes.temperature
 * is rounded to a whole number, half away from zero, into out->temperature
 * when it is a JSON number, otherwise it is "".
 * Values longer than their field are truncated.
 *
 * Returns 0 on success. Returns -1 if json or out is NULL, len is 0, the JSON
 * does not parse, the top level is not an object, or "state" is missing or not
 * a string. On failure out is set to empty strings when it is non-NULL.
 */
int ha_parse_state(const char *json, size_t len, ha_state_t *out);

/*
 * Build the request path for a state read, e.g. "/api/states/light.porch".
 * entity_id must be lowercase letters, digits, '_' and '.', with exactly one
 * '.', neither first nor last.
 *
 * Returns the number of characters written (excluding the NUL), or -1 if the
 * id is unsafe, out is NULL, or size is too small. On -1 out[0] is '\0' when
 * size is greater than 0.
 */
int ha_state_path(const char *entity_id, char *out, size_t size);

/*
 * Build the path and JSON body for a service call, e.g.
 * path "/api/services/light/toggle", body {"entity_id":"light.porch"}.
 * domain and service must be non-empty lowercase letters, digits or '_';
 * entity_id follows the same rules as ha_state_path.
 *
 * Returns the number of characters written to path (excluding the NUL), or -1
 * on any bad input or if either buffer is too small. On -1 both path[0] and
 * body[0] are '\0' when their size is greater than 0.
 */
int ha_service_request(const char *domain, const char *service, const char *entity_id,
                       char *path, size_t path_size, char *body, size_t body_size);

/*
 * Build the Authorization header value, e.g. "Bearer abc".
 * token must be non-empty printable ASCII (0x21..0x7E) only.
 *
 * Returns the number of characters written (excluding the NUL), or -1 on bad
 * input or if the buffer is too small. On -1 out[0] is '\0' when size is
 * greater than 0.
 */
int ha_auth_header(const char *token, char *out, size_t size);

/*
 * True if entity_id is a safe Home Assistant entity id: non-empty lowercase
 * letters, digits, '_' and '.', with exactly one '.', neither first nor last.
 */
bool ha_valid_entity_id(const char *entity_id);

#ifdef __cplusplus
}
#endif

#endif /* HA_API_H */
