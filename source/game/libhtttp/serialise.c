#include "htttp.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>


#define HTTTP_VERSION "HTTTP/1.0"


/* ===== HELPER PROTOTYPES ===== */

static int append(unsigned char *out, size_t out_size, size_t *offset, const void *data,
    size_t len);
static int append_headers(unsigned char *out, size_t out_size, size_t *offset,
    const htttp_header_t *headers, size_t count, size_t body_len);
static int append_str(unsigned char *out, size_t out_size, size_t *offset, const char *s);


/* ===== HELPERS ===== */

/**
 * Append len bytes to the output buffer, refusing to overflow it.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_NO_SPACE.
 */
static int append(unsigned char *out, size_t out_size, size_t *offset, const void *data,
    size_t len) {

    if (*offset + len > out_size) {

        return HTTTP_ERR_NO_SPACE;

    }

    memcpy(out + *offset, data, len);
    *offset += len;


    return HTTTP_ERR_NONE;

}


/**
 * Append every caller supplied header, then the computed Content-Length and the blank line that
 * ends the header section.
 *
 * Content-Length is always recomputed here rather than trusted from the caller, so a message can
 * never declare a length that disagrees with the bytes actually written.
 *
 * Returns HTTTP_ERR_NONE on success, else negative error code.
 */
static int append_headers(unsigned char *out, size_t out_size, size_t *offset,
    const htttp_header_t *headers, size_t count, size_t body_len) {

    char length_line[HTTTP_MAX_NAME + HTTTP_MAX_VALUE];
    int err;


    for (size_t i = 0; i < count; i++) {

        // skip any caller supplied length, the authoritative one is written below
        if (strcasecmp(headers[i].name, "Content-Length") == 0) {

            continue;

        }

        if ((err = append_str(out, out_size, offset, headers[i].name)) != HTTTP_ERR_NONE ||
            (err = append_str(out, out_size, offset, ": ")) != HTTTP_ERR_NONE ||
            (err = append_str(out, out_size, offset, headers[i].value)) != HTTTP_ERR_NONE ||
            (err = append_str(out, out_size, offset, "\r\n")) != HTTTP_ERR_NONE) {

            return err;

        }

    }

    // only messages carrying a body declare a length
    if (body_len > 0) {

        snprintf(length_line, sizeof(length_line), "Content-Length: %zu\r\n", body_len);

        if ((err = append_str(out, out_size, offset, length_line)) != HTTTP_ERR_NONE) {

            return err;

        }

    }


    // blank line terminates the header section
    return append_str(out, out_size, offset, "\r\n");

}


/**
 * Append a NUL terminated string to the output buffer.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_NO_SPACE.
 */
static int append_str(unsigned char *out, size_t out_size, size_t *offset, const char *s) {

    return append(out, out_size, offset, s, strlen(s));

}


/* ===== SERIALISING ===== */

/**
 * Serialise a request into a caller provided buffer.
 *
 * Returns HTTTP_ERR_NONE on success, else negative error code.
 */
int htttp_serialise_request(const htttp_request_t *req, unsigned char *out, size_t out_size,
    size_t *out_len) {

    int err;
    size_t offset = 0;


    if (req == NULL || out == NULL || out_len == NULL) {

        return HTTTP_ERR_MALFORMED;

    }


    /* ===== REQUEST LINE ===== */

    if ((err = append_str(out, out_size, &offset, htttp_method_to_string(req->method)))
            != HTTTP_ERR_NONE ||
        (err = append_str(out, out_size, &offset, " ")) != HTTTP_ERR_NONE ||
        (err = append_str(out, out_size, &offset, req->path)) != HTTTP_ERR_NONE ||
        (err = append_str(out, out_size, &offset, " " HTTTP_VERSION "\r\n")) != HTTTP_ERR_NONE) {

        return err;

    }


    /* ===== HEADERS ===== */

    err = append_headers(out, out_size, &offset, req->headers, req->header_count, req->body_len);
    if (err != HTTTP_ERR_NONE) {

        return err;

    }


    /* ===== BODY ===== */

    if ((err = append(out, out_size, &offset, req->body, req->body_len)) != HTTTP_ERR_NONE) {

        return err;

    }

    *out_len = offset;


    return HTTTP_ERR_NONE;

}


/**
 * Serialise a response into a caller provided buffer.
 *
 * A Date header is added automatically when the caller has not supplied one, since the
 * specification requires it on every response.
 *
 * Returns HTTTP_ERR_NONE on success, else negative error code.
 */
int htttp_serialise_response(const htttp_response_t *res, unsigned char *out, size_t out_size,
    size_t *out_len) {

    char date[HTTTP_MAX_VALUE];
    int err;
    htttp_response_t dated;
    const htttp_response_t *src;
    size_t offset = 0;
    char status_line[HTTTP_MAX_REASON + 32];


    if (res == NULL || out == NULL || out_len == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    src = res;

    // stamp a Date header when the caller left it out
    if (htttp_get_header(res->headers, res->header_count, "Date") == NULL) {

        if (htttp_format_date(date, sizeof(date)) != HTTTP_ERR_NONE) {

            return HTTTP_ERR_NO_SPACE;

        }

        dated = *res;
        if (htttp_set_header(dated.headers, &dated.header_count, "Date", date)
            != HTTTP_ERR_NONE) {

            return HTTTP_ERR_NO_SPACE;

        }

        src = &dated;

    }


    /* ===== STATUS LINE ===== */

    snprintf(status_line, sizeof(status_line), HTTTP_VERSION " %d %s\r\n", src->status,
        src->reason[0] != '\0' ? src->reason : htttp_reason_phrase(src->status));

    if ((err = append_str(out, out_size, &offset, status_line)) != HTTTP_ERR_NONE) {

        return err;

    }


    /* ===== HEADERS ===== */

    err = append_headers(out, out_size, &offset, src->headers, src->header_count, src->body_len);
    if (err != HTTTP_ERR_NONE) {

        return err;

    }


    /* ===== BODY ===== */

    if ((err = append(out, out_size, &offset, src->body, src->body_len)) != HTTTP_ERR_NONE) {

        return err;

    }

    *out_len = offset;


    return HTTTP_ERR_NONE;

}


/* ===== MESSAGE BUILDING ===== */

/**
 * Initialise a request with a method and path, clearing every other field.
 */
void htttp_request_init(htttp_request_t *req, htttp_method_t method, const char *path) {

    if (req == NULL) {

        return;

    }

    memset(req, 0, sizeof(*req));
    req->method = method;

    if (path != NULL) {

        snprintf(req->path, sizeof(req->path), "%s", path);

    }

}


/**
 * Initialise a response with a status code and its standard reason phrase.
 */
void htttp_response_init(htttp_response_t *res, int status) {

    if (res == NULL) {

        return;

    }

    memset(res, 0, sizeof(*res));
    res->status = status;

    snprintf(res->reason, sizeof(res->reason), "%s", htttp_reason_phrase(status));

}


/**
 * Set a header, replacing any existing entry with the same name.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_NO_SPACE if the table is full.
 */
int htttp_set_header(htttp_header_t *headers, size_t *count, const char *name, const char *value) {

    if (headers == NULL || count == NULL || name == NULL || value == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    // overwrite in place when the header is already present
    for (size_t i = 0; i < *count; i++) {

        if (strcasecmp(headers[i].name, name) == 0) {

            snprintf(headers[i].value, HTTTP_MAX_VALUE, "%s", value);

            return HTTTP_ERR_NONE;

        }

    }

    if (*count >= HTTTP_MAX_HEADERS) {

        return HTTTP_ERR_NO_SPACE;

    }

    snprintf(headers[*count].name, HTTTP_MAX_NAME, "%s", name);
    snprintf(headers[*count].value, HTTTP_MAX_VALUE, "%s", value);
    (*count)++;


    return HTTTP_ERR_NONE;

}


/**
 * Copy data into a message body.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_TOO_LARGE if it does not fit.
 */
int htttp_set_body(unsigned char *body, size_t *body_len, const void *data, size_t data_len) {

    if (body == NULL || body_len == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    if (data_len > HTTTP_MAX_BODY) {

        return HTTTP_ERR_TOO_LARGE;

    }

    if (data != NULL && data_len > 0) {

        memcpy(body, data, data_len);

    }

    *body_len = data_len;


    return HTTTP_ERR_NONE;

}


/* ===== FIELD ACCESS ===== */

/**
 * Look up a header value by name, case insensitively.
 *
 * Returns the value on success, else NULL.
 */
const char *htttp_get_header(const htttp_header_t *headers, size_t count, const char *name) {

    if (headers == NULL || name == NULL) {

        return NULL;

    }

    for (size_t i = 0; i < count; i++) {

        if (strcasecmp(headers[i].name, name) == 0) {

            return headers[i].value;

        }

    }


    return NULL;

}


/**
 * Map a method name to its enum value.
 *
 * Returns HTTTP_METHOD_UNKNOWN when the name is not recognised.
 */
htttp_method_t htttp_method_from_string(const char *s) {

    if (s == NULL) {

        return HTTTP_METHOD_UNKNOWN;

    }

    // methods are case sensitive, unlike header names
    if (strcmp(s, "JOIN") == 0) return HTTTP_METHOD_JOIN;
    if (strcmp(s, "LEAVE") == 0) return HTTTP_METHOD_LEAVE;
    if (strcmp(s, "START") == 0) return HTTTP_METHOD_START;
    if (strcmp(s, "MOVE") == 0) return HTTTP_METHOD_MOVE;
    if (strcmp(s, "ROTATE") == 0) return HTTTP_METHOD_ROTATE;
    if (strcmp(s, "DROP") == 0) return HTTTP_METHOD_DROP;
    if (strcmp(s, "HOLD") == 0) return HTTTP_METHOD_HOLD;
    if (strcmp(s, "STATE") == 0) return HTTTP_METHOD_STATE;


    return HTTTP_METHOD_UNKNOWN;

}


/**
 * Map a method enum value to its wire name.
 */
const char *htttp_method_to_string(htttp_method_t method) {

    switch (method) {

        case HTTTP_METHOD_JOIN: return "JOIN";
        case HTTTP_METHOD_LEAVE: return "LEAVE";
        case HTTTP_METHOD_START: return "START";
        case HTTTP_METHOD_MOVE: return "MOVE";
        case HTTTP_METHOD_ROTATE: return "ROTATE";
        case HTTTP_METHOD_DROP: return "DROP";
        case HTTTP_METHOD_HOLD: return "HOLD";
        case HTTTP_METHOD_STATE: return "STATE";
        default: return "UNKNOWN";

    }

}


/**
 * Map a status code to its reason phrase.
 */
const char *htttp_reason_phrase(int status) {

    switch (status) {

        case HTTTP_OK: return "OK";
        case HTTTP_CREATED: return "Created";
        case HTTTP_BAD_REQUEST: return "Bad Request";
        case HTTTP_UNAUTHORIZED: return "Unauthorized";
        case HTTTP_FORBIDDEN: return "Forbidden";
        case HTTTP_NOT_FOUND: return "Not Found";
        case HTTTP_CONFLICT: return "Conflict";
        case HTTTP_PAYLOAD_TOO_LARGE: return "Payload Too Large";
        case HTTTP_TOO_MANY_REQUESTS: return "Too Many Requests";
        case HTTTP_INTERNAL_ERROR: return "Internal Server Error";
        default: return "Unknown";

    }

}


/**
 * Map a parser error onto the status code the server should answer with.
 */
int htttp_error_to_status(int err) {

    switch (err) {

        case HTTTP_ERR_NONE: return HTTTP_OK;

        // an unparseable or truncated message is the client's fault
        case HTTTP_ERR_MALFORMED:
        case HTTTP_ERR_TRUNCATED:
        case HTTTP_ERR_VERSION:
        case HTTTP_ERR_METHOD: return HTTTP_BAD_REQUEST;

        // both size failures mean the client sent more than we accept
        case HTTTP_ERR_TOO_LARGE:
        case HTTTP_ERR_NO_SPACE: return HTTTP_PAYLOAD_TOO_LARGE;

        default: return HTTTP_INTERNAL_ERROR;

    }

}


/* ===== PATH HELPERS ===== */

/**
 * Parse a /room/<id> path.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_MALFORMED.
 */
int htttp_parse_room_path(const char *path, uint32_t *room_id) {

    int consumed = 0;
    unsigned int id;


    if (path == NULL || room_id == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    // %n reports where parsing stopped, so trailing junk can be rejected
    if (sscanf(path, "/room/%u%n", &id, &consumed) != 1 || path[consumed] != '\0') {

        return HTTTP_ERR_MALFORMED;

    }

    *room_id = (uint32_t) id;


    return HTTTP_ERR_NONE;

}


/**
 * Parse a /room/<id>/player/<pid> path.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_MALFORMED.
 */
int htttp_parse_player_path(const char *path, uint32_t *room_id, uint32_t *player_id) {

    int consumed = 0;
    unsigned int pid;
    unsigned int rid;


    if (path == NULL || room_id == NULL || player_id == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    if (sscanf(path, "/room/%u/player/%u%n", &rid, &pid, &consumed) != 2 ||
        path[consumed] != '\0') {

        return HTTTP_ERR_MALFORMED;

    }

    *room_id = (uint32_t) rid;
    *player_id = (uint32_t) pid;


    return HTTTP_ERR_NONE;

}


/* ===== DATE ===== */

/**
 * Write the current time as an RFC 1123 date.
 *
 * The day and month names are spelled out here rather than taken from strftime, because those are
 * locale dependent and the wire format is not.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_NO_SPACE.
 */
int htttp_format_date(char *out, size_t out_size) {

    static const char *days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int n;
    time_t now;
    struct tm tm_utc;


    if (out == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    now = time(NULL);

    if (gmtime_r(&now, &tm_utc) == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    n = snprintf(out, out_size, "%s, %02d %s %d %02d:%02d:%02d GMT",
        days[tm_utc.tm_wday], tm_utc.tm_mday, months[tm_utc.tm_mon], tm_utc.tm_year + 1900,
        tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec);

    if (n < 0 || (size_t) n >= out_size) {

        return HTTTP_ERR_NO_SPACE;

    }


    return HTTTP_ERR_NONE;

}


/* ===== INPUT CODEC ===== */

/**
 * Map a gameplay input onto the method and body that carry it.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_MALFORMED for inputs with no wire form.
 */
int htttp_input_to_command(tb_input_t input, htttp_method_t *method, const char **body) {

    if (method == NULL || body == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    switch (input) {

        case TB_INPUT_LEFT:
            *method = HTTTP_METHOD_MOVE;
            *body = "LEFT";
            break;

        case TB_INPUT_RIGHT:
            *method = HTTTP_METHOD_MOVE;
            *body = "RIGHT";
            break;

        case TB_INPUT_ROTATE_CW:
            *method = HTTTP_METHOD_ROTATE;
            *body = "CW";
            break;

        case TB_INPUT_ROTATE_CCW:
            *method = HTTTP_METHOD_ROTATE;
            *body = "CCW";
            break;

        case TB_INPUT_SOFT_DROP:
            *method = HTTTP_METHOD_DROP;
            *body = "SOFT";
            break;

        case TB_INPUT_HARD_DROP:
            *method = HTTTP_METHOD_DROP;
            *body = "HARD";
            break;

        case TB_INPUT_HOLD:
            *method = HTTTP_METHOD_HOLD;
            *body = "";
            break;

        // TB_INPUT_NONE is never sent, it means the player pressed nothing
        default:
            return HTTTP_ERR_MALFORMED;

    }


    return HTTTP_ERR_NONE;

}


/**
 * Map a received method and body back onto a gameplay input.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_MALFORMED if the pairing is not valid.
 */
int htttp_command_to_input(htttp_method_t method, const unsigned char *body, size_t body_len,
    tb_input_t *out) {

    char verb[16];


    if (out == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    // HOLD carries no body
    if (method == HTTTP_METHOD_HOLD) {

        *out = TB_INPUT_HOLD;

        return HTTTP_ERR_NONE;

    }

    if (body == NULL || body_len == 0 || body_len >= sizeof(verb)) {

        return HTTTP_ERR_MALFORMED;

    }

    // the body is raw frame bytes, so terminate a bounded copy before comparing
    memcpy(verb, body, body_len);
    verb[body_len] = '\0';

    switch (method) {

        case HTTTP_METHOD_MOVE:

            if (strcmp(verb, "LEFT") == 0) { *out = TB_INPUT_LEFT; return HTTTP_ERR_NONE; }
            if (strcmp(verb, "RIGHT") == 0) { *out = TB_INPUT_RIGHT; return HTTTP_ERR_NONE; }
            break;

        case HTTTP_METHOD_ROTATE:

            if (strcmp(verb, "CW") == 0) { *out = TB_INPUT_ROTATE_CW; return HTTTP_ERR_NONE; }
            if (strcmp(verb, "CCW") == 0) { *out = TB_INPUT_ROTATE_CCW; return HTTTP_ERR_NONE; }
            break;

        case HTTTP_METHOD_DROP:

            if (strcmp(verb, "SOFT") == 0) { *out = TB_INPUT_SOFT_DROP; return HTTTP_ERR_NONE; }
            if (strcmp(verb, "HARD") == 0) { *out = TB_INPUT_HARD_DROP; return HTTTP_ERR_NONE; }
            break;

        default:
            break;

    }


    return HTTTP_ERR_MALFORMED;

}
