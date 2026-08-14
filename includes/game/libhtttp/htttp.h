#ifndef HTTTP_H
#define HTTTP_H

#include <stddef.h>
#include <stdint.h>

#include "tetrisbrain.h"

/* ===== LIMITS ===== */

// frame size limit from the protocol specification
#define HTTTP_MAX_FRAME 65536

#define HTTTP_MAX_HEADERS 12
#define HTTTP_MAX_NAME 32
#define HTTTP_MAX_VALUE 128
#define HTTTP_MAX_PATH 128
#define HTTTP_MAX_REASON 32
#define HTTTP_MAX_BODY 1024

// encoded size of one serialised snapshot, see snapshot_codec.c
#define HTTTP_SNAPSHOT_LEN 240


/* ===== METHODS ===== */

// HOLD is an extension beyond the methods the specification requires. libtetrisbrain implements a
// hold slot and tetrisu already binds a key to it, so the protocol carries it rather than dropping
// a working game feature at the network boundary.
typedef enum {
    HTTTP_METHOD_UNKNOWN = 0,
    HTTTP_METHOD_JOIN,
    HTTTP_METHOD_LEAVE,
    HTTTP_METHOD_START,
    HTTTP_METHOD_MOVE,
    HTTTP_METHOD_ROTATE,
    HTTTP_METHOD_DROP,
    HTTTP_METHOD_HOLD,
    HTTTP_METHOD_STATE
} htttp_method_t;


/* ===== STATUS CODES ===== */

typedef enum {
    HTTTP_OK = 200,
    HTTTP_CREATED = 201,
    HTTTP_BAD_REQUEST = 400,
    HTTTP_UNAUTHORIZED = 401,
    HTTTP_FORBIDDEN = 403,
    HTTTP_NOT_FOUND = 404,
    HTTTP_CONFLICT = 409,
    HTTTP_PAYLOAD_TOO_LARGE = 413,
    HTTTP_TOO_MANY_REQUESTS = 429,
    HTTTP_INTERNAL_ERROR = 500
} htttp_status_t;


/* ===== ERROR CODES ===== */

// negative so callers can distinguish them from byte counts, and each maps onto the status code
// the server should answer with, see htttp_error_to_status()
typedef enum {
    HTTTP_ERR_NONE = 0,
    HTTTP_ERR_MALFORMED = -1,
    HTTTP_ERR_METHOD = -2,
    HTTTP_ERR_VERSION = -3,
    HTTTP_ERR_TOO_LARGE = -4,
    HTTTP_ERR_TRUNCATED = -5,
    HTTTP_ERR_NO_SPACE = -6
} htttp_err_t;


/* ===== MESSAGES ===== */

typedef struct {
    char name[HTTTP_MAX_NAME];
    char value[HTTTP_MAX_VALUE];
} htttp_header_t;

typedef struct {
    htttp_method_t method;
    char path[HTTTP_MAX_PATH];
    htttp_header_t headers[HTTTP_MAX_HEADERS];
    size_t header_count;
    unsigned char body[HTTTP_MAX_BODY];
    size_t body_len;
} htttp_request_t;

typedef struct {
    int status;
    char reason[HTTTP_MAX_REASON];
    htttp_header_t headers[HTTTP_MAX_HEADERS];
    size_t header_count;
    unsigned char body[HTTTP_MAX_BODY];
    size_t body_len;
} htttp_response_t;


/* ===== PARSING ===== */

int htttp_parse_request(const unsigned char *buf, size_t len, htttp_request_t *out);
int htttp_parse_response(const unsigned char *buf, size_t len, htttp_response_t *out);


/* ===== SERIALISING ===== */

int htttp_serialise_request(const htttp_request_t *req, unsigned char *out, size_t out_size,
    size_t *out_len);
int htttp_serialise_response(const htttp_response_t *res, unsigned char *out, size_t out_size,
    size_t *out_len);


/* ===== MESSAGE BUILDING ===== */

void htttp_request_init(htttp_request_t *req, htttp_method_t method, const char *path);
void htttp_response_init(htttp_response_t *res, int status);
int htttp_set_header(htttp_header_t *headers, size_t *count, const char *name, const char *value);
int htttp_set_body(unsigned char *body, size_t *body_len, const void *data, size_t data_len);


/* ===== FIELD ACCESS ===== */

const char *htttp_get_header(const htttp_header_t *headers, size_t count, const char *name);
htttp_method_t htttp_method_from_string(const char *s);
const char *htttp_method_to_string(htttp_method_t method);
const char *htttp_reason_phrase(int status);
int htttp_error_to_status(int err);


/* ===== PATH HELPERS ===== */

int htttp_parse_room_path(const char *path, uint32_t *room_id);
int htttp_parse_player_path(const char *path, uint32_t *room_id, uint32_t *player_id);


/* ===== DATE ===== */

int htttp_format_date(char *out, size_t out_size);


/* ===== SNAPSHOT CODEC ===== */

int htttp_encode_snapshot(const tb_snapshot_t *snap, unsigned char *out, size_t out_size,
    size_t *out_len);
int htttp_decode_snapshot(const unsigned char *buf, size_t len, tb_snapshot_t *out);


/* ===== INPUT CODEC ===== */

int htttp_input_to_command(tb_input_t input, htttp_method_t *method, const char **body);
int htttp_command_to_input(htttp_method_t method, const unsigned char *body, size_t body_len,
    tb_input_t *out);

#endif
