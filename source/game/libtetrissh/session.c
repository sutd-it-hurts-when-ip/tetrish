#include "tetrissh.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <openssl/crypto.h>


/*
 * Record layer.
 *
 * Every post-handshake byte travels as:
 *
 *   [4-byte big-endian length][IV (16) || AES-CBC ciphertext || HMAC-SHA256 (32)]
 *
 * The body is produced by the vendored PA2 session_encrypt()/session_decrypt(), used unmodified as
 * the assignment requires. Those split the 32-byte session key into a 16-byte HMAC key and a
 * 16-byte AES key, so the cipher is AES-128-CBC with an encrypt-then-MAC HMAC-SHA256 tag, verified
 * with a constant time compare before anything is decrypted.
 *
 * The wrappers below exist only to move between common.c's malloc'd buffers and the fixed buffers
 * the rest of libtetrissh uses, and to bound the sizes before any allocation happens.
 */

// how long a single blocked write may wait for the peer to drain before giving up
#define SH_WRITE_TIMEOUT_MS 1000


/* ===== HELPER PROTOTYPES ===== */

static uint32_t get_u32(const unsigned char *buf);
static void put_u32(unsigned char *buf, uint32_t value);


/* ===== HELPERS ===== */

/**
 * Read a big-endian 32-bit length prefix.
 */
static uint32_t get_u32(const unsigned char *buf) {

    return ((uint32_t) buf[0] << 24) | ((uint32_t) buf[1] << 16) |
           ((uint32_t) buf[2] << 8) | (uint32_t) buf[3];

}


/**
 * Write a big-endian 32-bit length prefix.
 */
static void put_u32(unsigned char *buf, uint32_t value) {

    buf[0] = (unsigned char) (value >> 24);
    buf[1] = (unsigned char) (value >> 16);
    buf[2] = (unsigned char) (value >> 8);
    buf[3] = (unsigned char) value;

}


/* ===== RECORD LAYER ===== */

/**
 * Seal a plaintext record into IV || ciphertext || tag.
 *
 * Returns SH_OK on success, else negative error code.
 */
int sh_seal(const unsigned char key[SH_KEY_LEN], const unsigned char *plain, size_t plain_len,
    unsigned char *out, size_t out_size, size_t *out_len) {

    size_t sealed_len = 0;
    unsigned char *token;


    if (key == NULL || plain == NULL || out == NULL || out_len == NULL) {

        return SH_ERR_PROTOCOL;

    }

    // bound the input before common.c allocates anything for it
    if (plain_len > SH_MAX_PLAIN) {

        return SH_ERR_TOO_LARGE;

    }

    token = session_encrypt(key, plain, plain_len, &sealed_len);
    if (token == NULL) {

        return SH_ERR_CRYPTO;

    }

    // common.c returns a heap buffer, the rest of libtetrissh works in caller supplied ones
    if (sealed_len > out_size) {

        OPENSSL_cleanse(token, sealed_len);
        free(token);

        return SH_ERR_TOO_LARGE;

    }

    memcpy(out, token, sealed_len);

    OPENSSL_cleanse(token, sealed_len);
    free(token);

    *out_len = sealed_len;


    return SH_OK;

}


/**
 * Open a sealed record, verifying its tag before decrypting.
 *
 * session_decrypt checks the HMAC with a constant time compare and returns NULL rather than
 * decrypting anything when it does not match, so a forged or altered record never reaches the
 * cipher.
 *
 * Returns SH_OK on success, else negative error code.
 */
int sh_open(const unsigned char key[SH_KEY_LEN], const unsigned char *sealed, size_t sealed_len,
    unsigned char *out, size_t out_size, size_t *out_len) {

    unsigned char *plain;
    size_t plain_len = 0;


    if (key == NULL || sealed == NULL || out == NULL || out_len == NULL) {

        return SH_ERR_PROTOCOL;

    }

    // must hold an IV, at least one cipher block, and a tag
    if (sealed_len < SH_IV_LEN + SH_BLOCK_LEN + SH_TAG_LEN) {

        return SH_ERR_PROTOCOL;

    }

    // CBC ciphertext is always a whole number of blocks
    if ((sealed_len - SH_IV_LEN - SH_TAG_LEN) % SH_BLOCK_LEN != 0) {

        return SH_ERR_PROTOCOL;

    }

    plain = session_decrypt(key, sealed, sealed_len, &plain_len);

    // a failed tag check and a malformed record are indistinguishable here, and both mean the
    // record cannot be trusted
    if (plain == NULL) {

        return SH_ERR_AUTH;

    }

    if (plain_len > out_size) {

        OPENSSL_cleanse(plain, plain_len);
        free(plain);

        return SH_ERR_TOO_LARGE;

    }

    memcpy(out, plain, plain_len);

    OPENSSL_cleanse(plain, plain_len);
    free(plain);

    *out_len = plain_len;


    return SH_OK;

}


/* ===== SESSION IO ===== */

/**
 * Initialise an established session over an already connected socket.
 */
void sh_session_init(sh_session_t *session, int fd, const unsigned char key[SH_KEY_LEN]) {

    if (session == NULL) {

        return;

    }

    memset(session, 0, sizeof(*session));

    session->fd = fd;
    session->established = 1;

    if (key != NULL) {

        memcpy(session->key, key, SH_KEY_LEN);

    }

}


/**
 * Seal and write one record.
 *
 * The socket may be non-blocking, so a short write is retried after waiting briefly for the peer
 * to drain. A peer that never drains is dropped rather than allowed to stall the caller forever.
 *
 * Returns SH_OK on success, else negative error code.
 */
int sh_send(sh_session_t *session, const void *plain, size_t plain_len) {

    unsigned char frame[SH_LEN_PREFIX + SH_MAX_SEALED];
    size_t offset = 0;
    int result;
    size_t sealed_len = 0;
    size_t total;


    if (session == NULL || !session->established) {

        return SH_ERR_STATE;

    }

    result = sh_seal(session->key, plain, plain_len, frame + SH_LEN_PREFIX,
        sizeof(frame) - SH_LEN_PREFIX, &sealed_len);
    if (result != SH_OK) {

        return result;

    }

    put_u32(frame, (uint32_t) sealed_len);
    total = SH_LEN_PREFIX + sealed_len;

    while (offset < total) {

        ssize_t n;


        // MSG_NOSIGNAL keeps a dead peer from raising SIGPIPE, the error surfaces as EPIPE
        n = send(session->fd, frame + offset, total - offset, MSG_NOSIGNAL);

        if (n > 0) {

            offset += (size_t) n;
            continue;

        }

        if (n == -1 && errno == EINTR) {

            continue;

        }

        // socket buffer is full, wait briefly for the peer to read
        if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {

            struct pollfd pfd = { .fd = session->fd, .events = POLLOUT, .revents = 0 };


            if (poll(&pfd, 1, SH_WRITE_TIMEOUT_MS) > 0) {

                continue;

            }

            return SH_ERR_IO;

        }

        return SH_ERR_IO;

    }


    return SH_OK;

}


/**
 * Read and open the next complete record, without blocking.
 *
 * Partial frames accumulate across calls. Several records may arrive in a single read, so the
 * buffer is always checked before the socket.
 *
 * Returns SH_OK when a record was written to out, SH_AGAIN when none is ready yet, SH_CLOSED when
 * the peer hung up, else negative error code.
 */
int sh_recv(sh_session_t *session, void *out, size_t out_size, size_t *out_len) {

    if (session == NULL || !session->established || out == NULL || out_len == NULL) {

        return SH_ERR_STATE;

    }

    for (;;) {

        ssize_t n;
        uint32_t sealed_len;


        /* ===== COMPLETE FRAME ALREADY BUFFERED ===== */

        if (session->rx_len >= SH_LEN_PREFIX) {

            sealed_len = get_u32(session->rx);

            // reject an absurd length before trusting it to size anything
            if (sealed_len > SH_MAX_SEALED) {

                return SH_ERR_TOO_LARGE;

            }

            if (session->rx_len >= SH_LEN_PREFIX + sealed_len) {

                int result;
                size_t remaining;


                result = sh_open(session->key, session->rx + SH_LEN_PREFIX, sealed_len, out,
                    out_size, out_len);
                if (result != SH_OK) {

                    return result;

                }

                // shift any bytes belonging to the next frame down to the front
                remaining = session->rx_len - SH_LEN_PREFIX - sealed_len;
                if (remaining > 0) {

                    memmove(session->rx, session->rx + SH_LEN_PREFIX + sealed_len, remaining);

                }

                session->rx_len = remaining;

                return SH_OK;

            }

        }


        /* ===== READ MORE ===== */

        n = recv(session->fd, session->rx + session->rx_len,
            sizeof(session->rx) - session->rx_len, 0);

        if (n > 0) {

            session->rx_len += (size_t) n;
            continue;

        }

        // peer closed cleanly
        if (n == 0) {

            return SH_CLOSED;

        }

        if (errno == EINTR) {

            continue;

        }

        // nothing more to read right now
        if (errno == EAGAIN || errno == EWOULDBLOCK) {

            return SH_AGAIN;

        }

        return SH_ERR_IO;

    }

}


/**
 * Close a session and wipe its key material.
 */
void sh_close(sh_session_t *session) {

    if (session == NULL) {

        return;

    }

    if (session->fd >= 0) {

        close(session->fd);
        session->fd = -1;

    }

    // the key must not outlive the session in memory
    OPENSSL_cleanse(session->key, sizeof(session->key));

    session->established = 0;
    session->rx_len = 0;

}


/* ===== CERTIFICATE LOADING ===== */

/**
 * Load the server private key and read its certificate into memory as PEM.
 *
 * The certificate is kept as raw PEM because it is sent verbatim during every handshake.
 *
 * Returns SH_OK on success, else negative error code.
 */
int sh_load_server_identity(const char *cert_path, const char *key_path, EVP_PKEY **priv_key,
    unsigned char *cert_pem, size_t cert_pem_size, size_t *cert_pem_len) {

    FILE *f;
    size_t n;


    if (cert_path == NULL || key_path == NULL || priv_key == NULL || cert_pem == NULL ||
        cert_pem_len == NULL) {

        return SH_ERR_PROTOCOL;

    }

    *priv_key = load_private_key(key_path);
    if (*priv_key == NULL) {

        return SH_ERR_CRYPTO;

    }

    f = fopen(cert_path, "rb");
    if (f == NULL) {

        EVP_PKEY_free(*priv_key);
        *priv_key = NULL;

        return SH_ERR_IO;

    }

    n = fread(cert_pem, 1, cert_pem_size, f);

    // a certificate that fills the buffer exactly may have been truncated
    if (n == 0 || n == cert_pem_size) {

        fclose(f);
        EVP_PKEY_free(*priv_key);
        *priv_key = NULL;

        return SH_ERR_IO;

    }

    fclose(f);

    *cert_pem_len = n;


    return SH_OK;

}


/* ===== UTILITY ===== */

/**
 * Put a socket into non-blocking mode.
 *
 * Returns SH_OK on success, else SH_ERR_IO.
 */
int sh_set_nonblocking(int fd) {

    int flags;


    flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) {

        return SH_ERR_IO;

    }

    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) {

        return SH_ERR_IO;

    }


    return SH_OK;

}


/**
 * Map a result code to a short description for logging.
 */
const char *sh_strerror(int result) {

    switch (result) {

        case SH_OK: return "ok";
        case SH_AGAIN: return "incomplete";
        case SH_CLOSED: return "peer closed";
        case SH_ERR_IO: return "socket error";
        case SH_ERR_PROTOCOL: return "protocol violation";
        case SH_ERR_CRYPTO: return "crypto failure";
        case SH_ERR_AUTH: return "authentication failure";
        case SH_ERR_TOO_LARGE: return "message too large";
        case SH_ERR_STATE: return "invalid state";
        default: return "unknown";

    }

}
