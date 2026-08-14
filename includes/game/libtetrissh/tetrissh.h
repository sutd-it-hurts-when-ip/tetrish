#ifndef TETRISSH_H
#define TETRISSH_H

#include <stddef.h>
#include <stdint.h>

#include "libs/common.h"

/* ===== LIMITS ===== */

// session key is 32 bytes, used whole as the AES-256 key
#define SH_KEY_LEN 32

// client nonce proving freshness of the server signature
#define SH_NONCE_LEN 32

// AES-256-CBC initialisation vector, and the HMAC-SHA256 tag appended to every record
#define SH_IV_LEN 16
#define SH_TAG_LEN 32
#define SH_BLOCK_LEN 16

// every frame is prefixed with a 4-byte big-endian length
#define SH_LEN_PREFIX 4

// largest plaintext a single record may carry, matching the HTTTP frame ceiling
#define SH_MAX_PLAIN 65536

// worst case sealed size: IV, plaintext rounded up a whole padding block, then the tag
#define SH_MAX_SEALED (SH_IV_LEN + SH_MAX_PLAIN + SH_BLOCK_LEN + SH_TAG_LEN)

// handshake blobs are far smaller than records, this bounds certificate and signature reads
#define SH_MAX_HANDSHAKE_BLOB 8192

// a peer that has not finished the handshake within this many seconds is dropped
#define SH_HANDSHAKE_TIMEOUT_S 10


/* ===== RESULT CODES ===== */

typedef enum {
    SH_OK = 0,

    // no complete frame is available yet, caller should poll and retry
    SH_AGAIN = 1,

    // peer closed the connection cleanly
    SH_CLOSED = 2,

    SH_ERR_IO = -1,
    SH_ERR_PROTOCOL = -2,
    SH_ERR_CRYPTO = -3,
    SH_ERR_AUTH = -4,
    SH_ERR_TOO_LARGE = -5,
    SH_ERR_STATE = -6
} sh_result_t;


/* ===== SESSION ===== */

/*
 * An established secure session over one socket.
 *
 * Reads are non-blocking and incremental: recv() may return any fraction of a frame, so partial
 * bytes accumulate in rx until a whole frame is present. Writes use a blocking helper because
 * every message the server sends is small and bounded.
 */
typedef struct {
    int fd;
    unsigned char key[SH_KEY_LEN];
    int established;

    // accumulation buffer for partially received frames
    unsigned char rx[SH_LEN_PREFIX + SH_MAX_SEALED];
    size_t rx_len;
} sh_session_t;


/* ===== SERVER HANDSHAKE ===== */

typedef enum {
    SH_SRV_AWAIT_NONCE = 0,
    SH_SRV_AWAIT_KEY,
    SH_SRV_DONE,
    SH_SRV_FAILED
} sh_server_state_t;

/*
 * Server side handshake progress for one connection.
 *
 * The master runs this from its poll loop, so it must never block. Each call consumes whatever
 * bytes are available and returns SH_AGAIN if the step is incomplete, letting one slow client
 * stall only itself.
 */
typedef struct {
    sh_server_state_t state;
    int fd;

    // partially received handshake blob
    unsigned char rx[SH_LEN_PREFIX + SH_MAX_HANDSHAKE_BLOB];
    size_t rx_len;

    unsigned char nonce[SH_NONCE_LEN];
    unsigned char key[SH_KEY_LEN];
} sh_handshake_t;

void sh_server_init(sh_handshake_t *hs, int fd);
int sh_server_step(sh_handshake_t *hs, EVP_PKEY *priv_key, const unsigned char *cert_pem,
    size_t cert_pem_len);
void sh_server_adopt(sh_session_t *session, const sh_handshake_t *hs);


/* ===== CLIENT HANDSHAKE ===== */

int sh_client_handshake(sh_session_t *session, int fd, const char *ca_path);


/* ===== SESSION IO ===== */

void sh_session_init(sh_session_t *session, int fd, const unsigned char key[SH_KEY_LEN]);
int sh_send(sh_session_t *session, const void *plain, size_t plain_len);
int sh_recv(sh_session_t *session, void *out, size_t out_size, size_t *out_len);
void sh_close(sh_session_t *session);


/* ===== RECORD LAYER ===== */

int sh_seal(const unsigned char key[SH_KEY_LEN], const unsigned char *plain, size_t plain_len,
    unsigned char *out, size_t out_size, size_t *out_len);
int sh_open(const unsigned char key[SH_KEY_LEN], const unsigned char *sealed, size_t sealed_len,
    unsigned char *out, size_t out_size, size_t *out_len);


/* ===== CERTIFICATE LOADING ===== */

int sh_load_server_identity(const char *cert_path, const char *key_path, EVP_PKEY **priv_key,
    unsigned char *cert_pem, size_t cert_pem_size, size_t *cert_pem_len);


/* ===== UTILITY ===== */

int sh_set_nonblocking(int fd);
const char *sh_strerror(int result);

#endif
