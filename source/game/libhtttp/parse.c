#include "htttp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


// the only protocol version this implementation speaks
#define HTTTP_VERSION "HTTTP/1.0"
#define HTTTP_VERSION_LEN 9


/* ===== HELPER PROTOTYPES ===== */

static int copy_token(char *dst, size_t dst_size, const unsigned char *src, size_t src_len);
static const unsigned char *find_crlf(const unsigned char *buf, size_t len);
static int parse_body(const unsigned char *buf, size_t len, const htttp_header_t *headers,
    size_t header_count, unsigned char *body, size_t *body_len);
static int parse_headers(const unsigned char *buf, size_t len, htttp_header_t *headers,
    size_t *count, size_t *consumed);


/* ===== HELPERS ===== */

/**
 * Copy src_len bytes into a NUL terminated destination buffer.
 *
 * Input arrives as a decrypted frame rather than a C string, so every copy out of it is bounded
 * explicitly instead of relying on a terminator.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_MALFORMED if the token does not fit.
 */
static int copy_token(char *dst, size_t dst_size, const unsigned char *src, size_t src_len) {

    // reject rather than truncate, a silently shortened path or header would change meaning
    if (src_len >= dst_size) {

        return HTTTP_ERR_MALFORMED;

    }

    memcpy(dst, src, src_len);
    dst[src_len] = '\0';


    return HTTTP_ERR_NONE;

}


/**
 * Find the next CRLF sequence within the first len bytes of buf.
 *
 * Returns pointer to the CR on success, else NULL.
 */
static const unsigned char *find_crlf(const unsigned char *buf, size_t len) {

    // stop one short so reading the LF is always in bounds
    for (size_t i = 0; i + 1 < len; i++) {

        if (buf[i] == '\r' && buf[i + 1] == '\n') {

            return &buf[i];

        }

    }


    return NULL;

}


/**
 * Validate and copy the message body against the declared Content-Length.
 *
 * Returns HTTTP_ERR_NONE on success, else negative error code.
 */
static int parse_body(const unsigned char *buf, size_t len, const htttp_header_t *headers,
    size_t header_count, unsigned char *body, size_t *body_len) {

    const char *content_length;
    char *end;
    long declared;


    content_length = htttp_get_header(headers, header_count, "Content-Length");

    // a message with no body must not declare one
    if (content_length == NULL) {

        *body_len = 0;

        return len == 0 ? HTTTP_ERR_NONE : HTTTP_ERR_MALFORMED;

    }

    declared = strtol(content_length, &end, 10);

    // reject non-numeric or negative lengths outright
    if (end == content_length || *end != '\0' || declared < 0) {

        return HTTTP_ERR_MALFORMED;

    }

    // oversized bodies are refused before any copying, this is what answers 413
    if ((size_t) declared > HTTTP_MAX_BODY) {

        return HTTTP_ERR_TOO_LARGE;

    }

    // the session layer delivers whole frames, so a short body means a corrupt message
    if ((size_t) declared > len) {

        return HTTTP_ERR_TRUNCATED;

    }

    // require an exact match so trailing bytes can never be smuggled past the parser
    if ((size_t) declared != len) {

        return HTTTP_ERR_MALFORMED;

    }

    memcpy(body, buf, (size_t) declared);
    *body_len = (size_t) declared;


    return HTTTP_ERR_NONE;

}


/**
 * Parse header lines up to and including the terminating blank line.
 *
 * Writes the number of bytes consumed to consumed, so the caller can locate the body.
 *
 * Returns HTTTP_ERR_NONE on success, else negative error code.
 */
static int parse_headers(const unsigned char *buf, size_t len, htttp_header_t *headers,
    size_t *count, size_t *consumed) {

    size_t offset = 0;


    *count = 0;

    while (offset < len) {

        const unsigned char *colon;
        const unsigned char *crlf;
        size_t line_len;
        size_t name_len;
        const unsigned char *value;
        size_t value_len;


        crlf = find_crlf(buf + offset, len - offset);

        // headers must always terminate with a blank line
        if (crlf == NULL) {

            return HTTTP_ERR_MALFORMED;

        }

        line_len = (size_t) (crlf - (buf + offset));

        // blank line ends the header section
        if (line_len == 0) {

            *consumed = offset + 2;

            return HTTTP_ERR_NONE;

        }

        // refuse to overflow the fixed header table
        if (*count >= HTTTP_MAX_HEADERS) {

            return HTTTP_ERR_NO_SPACE;

        }

        // split the line on the first colon
        colon = memchr(buf + offset, ':', line_len);
        if (colon == NULL) {

            return HTTTP_ERR_MALFORMED;

        }

        name_len = (size_t) (colon - (buf + offset));
        if (name_len == 0) {

            return HTTTP_ERR_MALFORMED;

        }

        // skip optional whitespace between the colon and the value
        value = colon + 1;
        value_len = line_len - name_len - 1;
        while (value_len > 0 && (*value == ' ' || *value == '\t')) {

            value++;
            value_len--;

        }

        if (copy_token(headers[*count].name, HTTTP_MAX_NAME, buf + offset, name_len)
            != HTTTP_ERR_NONE) {

            return HTTTP_ERR_MALFORMED;

        }

        if (copy_token(headers[*count].value, HTTTP_MAX_VALUE, value, value_len)
            != HTTTP_ERR_NONE) {

            return HTTTP_ERR_MALFORMED;

        }

        (*count)++;

        // step past this line and its CRLF
        offset += line_len + 2;

    }


    // ran out of input before the blank line
    return HTTTP_ERR_MALFORMED;

}


/* ===== FUNCTIONS ===== */

/**
 * Parse a complete HTTTP request from a decrypted frame.
 *
 * Returns HTTTP_ERR_NONE on success, else negative error code.
 */
int htttp_parse_request(const unsigned char *buf, size_t len, htttp_request_t *out) {

    size_t consumed = 0;
    const unsigned char *crlf;
    int err;
    size_t line_len;
    char method[HTTTP_MAX_NAME];
    const unsigned char *path_start;
    size_t path_len;
    const unsigned char *sp1;
    const unsigned char *sp2;
    size_t version_len;


    if (buf == NULL || out == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    // enforce the protocol frame ceiling before touching the contents
    if (len > HTTTP_MAX_FRAME) {

        return HTTTP_ERR_TOO_LARGE;

    }

    memset(out, 0, sizeof(*out));


    /* ===== REQUEST LINE ===== */

    crlf = find_crlf(buf, len);
    if (crlf == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    line_len = (size_t) (crlf - buf);

    // request line is METHOD SP PATH SP VERSION
    sp1 = memchr(buf, ' ', line_len);
    if (sp1 == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    sp2 = memchr(sp1 + 1, ' ', line_len - (size_t) (sp1 + 1 - buf));
    if (sp2 == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    // method
    if (copy_token(method, sizeof(method), buf, (size_t) (sp1 - buf)) != HTTTP_ERR_NONE) {

        return HTTTP_ERR_METHOD;

    }

    out->method = htttp_method_from_string(method);
    if (out->method == HTTTP_METHOD_UNKNOWN) {

        return HTTTP_ERR_METHOD;

    }

    // path
    path_start = sp1 + 1;
    path_len = (size_t) (sp2 - path_start);
    if (path_len == 0) {

        return HTTTP_ERR_MALFORMED;

    }

    if (copy_token(out->path, HTTTP_MAX_PATH, path_start, path_len) != HTTTP_ERR_NONE) {

        return HTTTP_ERR_MALFORMED;

    }

    // version must match exactly, no negotiation is supported
    version_len = line_len - (size_t) (sp2 + 1 - buf);
    if (version_len != HTTTP_VERSION_LEN || memcmp(sp2 + 1, HTTTP_VERSION, HTTTP_VERSION_LEN) != 0) {

        return HTTTP_ERR_VERSION;

    }


    /* ===== HEADERS ===== */

    err = parse_headers(buf + line_len + 2, len - line_len - 2, out->headers, &out->header_count,
        &consumed);
    if (err != HTTTP_ERR_NONE) {

        return err;

    }


    /* ===== BODY ===== */

    consumed += line_len + 2;

    return parse_body(buf + consumed, len - consumed, out->headers, out->header_count, out->body,
        &out->body_len);

}


/**
 * Parse a complete HTTTP response from a decrypted frame.
 *
 * Returns HTTTP_ERR_NONE on success, else negative error code.
 */
int htttp_parse_response(const unsigned char *buf, size_t len, htttp_response_t *out) {

    char code[HTTTP_MAX_NAME];
    size_t consumed = 0;
    const unsigned char *crlf;
    char *end;
    int err;
    size_t line_len;
    const unsigned char *sp1;
    const unsigned char *sp2;
    long status;


    if (buf == NULL || out == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    if (len > HTTTP_MAX_FRAME) {

        return HTTTP_ERR_TOO_LARGE;

    }

    memset(out, 0, sizeof(*out));


    /* ===== STATUS LINE ===== */

    crlf = find_crlf(buf, len);
    if (crlf == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    line_len = (size_t) (crlf - buf);

    // status line is VERSION SP CODE SP REASON
    sp1 = memchr(buf, ' ', line_len);
    if (sp1 == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    // version comes first on a response
    if ((size_t) (sp1 - buf) != HTTTP_VERSION_LEN ||
        memcmp(buf, HTTTP_VERSION, HTTTP_VERSION_LEN) != 0) {

        return HTTTP_ERR_VERSION;

    }

    sp2 = memchr(sp1 + 1, ' ', line_len - (size_t) (sp1 + 1 - buf));
    if (sp2 == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    // status code
    if (copy_token(code, sizeof(code), sp1 + 1, (size_t) (sp2 - sp1 - 1)) != HTTTP_ERR_NONE) {

        return HTTTP_ERR_MALFORMED;

    }

    status = strtol(code, &end, 10);
    if (end == code || *end != '\0' || status < 100 || status > 599) {

        return HTTTP_ERR_MALFORMED;

    }

    out->status = (int) status;

    // reason phrase runs to the end of the line
    if (copy_token(out->reason, HTTTP_MAX_REASON, sp2 + 1,
        line_len - (size_t) (sp2 + 1 - buf)) != HTTTP_ERR_NONE) {

        return HTTTP_ERR_MALFORMED;

    }


    /* ===== HEADERS ===== */

    err = parse_headers(buf + line_len + 2, len - line_len - 2, out->headers, &out->header_count,
        &consumed);
    if (err != HTTTP_ERR_NONE) {

        return err;

    }


    /* ===== BODY ===== */

    consumed += line_len + 2;

    return parse_body(buf + consumed, len - consumed, out->headers, out->header_count, out->body,
        &out->body_len);

}
