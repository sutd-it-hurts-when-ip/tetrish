#include "tetrissh.h"

#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>


/*
 * Server side of the handshake.
 *
 *   1. client -> server   fresh 32-byte nonce
 *   2. server -> client   X.509 certificate, PEM
 *   3. server -> client   RSA-PSS signature over that nonce
 *   4. client -> server   RSA-OAEP wrapped 32-byte session key
 *
 * Signing the client's nonce, rather than anything the server chooses, is what makes the proof
 * fresh: a recorded signature from an earlier session is worthless against a new nonce.
 *
 * This runs inside the master's poll loop, so it never blocks. Each call consumes whatever bytes
 * have arrived and returns SH_AGAIN if the step is unfinished, which means a slow or hostile peer
 * stalls only its own connection.
 */

#define SH_WRITE_TIMEOUT_MS 1000


/* ===== HELPER PROTOTYPES ===== */

static void consume_blob(unsigned char *rx, size_t *rx_len, uint32_t payload_len);
static uint32_t get_u32(const unsigned char *buf);
static void put_u32(unsigned char *buf, uint32_t value);
static int read_blob(int fd, unsigned char *rx, size_t rx_size, size_t *rx_len,
    const unsigned char **payload, uint32_t *payload_len);
static int send_identity(sh_handshake_t *hs, EVP_PKEY *priv_key, const unsigned char *cert_pem,
    size_t cert_pem_len);
static int write_blob(int fd, const unsigned char *data, size_t len);


/* ===== HELPERS ===== */

/**
 * Remove a consumed blob from the buffer, keeping whatever followed it.
 *
 * A peer may pipeline: the wrapped session key and the first request can arrive in a single read.
 * Discarding the whole buffer here would silently drop that request and deadlock both sides, so
 * trailing bytes are shifted down instead.
 */
static void consume_blob(unsigned char *rx, size_t *rx_len, uint32_t payload_len) {

    size_t consumed = SH_LEN_PREFIX + payload_len;
    size_t remaining = *rx_len - consumed;


    if (remaining > 0) {

        memmove(rx, rx + consumed, remaining);

    }

    *rx_len = remaining;

}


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


/**
 * Accumulate bytes until one whole length-prefixed blob is buffered.
 *
 * On success payload points into rx and the blob is removed from the buffer on the next call.
 *
 * Returns SH_OK when a blob is ready, SH_AGAIN when more bytes are needed, SH_CLOSED when the peer
 * hung up, else negative error code.
 */
static int read_blob(int fd, unsigned char *rx, size_t rx_size, size_t *rx_len,
    const unsigned char **payload, uint32_t *payload_len) {

    for (;;) {

        ssize_t n;
        uint32_t len;


        if (*rx_len >= SH_LEN_PREFIX) {

            len = get_u32(rx);

            // bound the declared size before it is used to size anything
            if (len > SH_MAX_HANDSHAKE_BLOB) {

                return SH_ERR_TOO_LARGE;

            }

            if (*rx_len >= SH_LEN_PREFIX + len) {

                *payload = rx + SH_LEN_PREFIX;
                *payload_len = len;

                return SH_OK;

            }

        }

        n = recv(fd, rx + *rx_len, rx_size - *rx_len, 0);

        if (n > 0) {

            *rx_len += (size_t) n;
            continue;

        }

        if (n == 0) {

            return SH_CLOSED;

        }

        if (errno == EINTR) {

            continue;

        }

        if (errno == EAGAIN || errno == EWOULDBLOCK) {

            return SH_AGAIN;

        }

        return SH_ERR_IO;

    }

}


/**
 * Sign the client nonce and send the certificate followed by the signature.
 *
 * Returns SH_OK on success, else negative error code.
 */
static int send_identity(sh_handshake_t *hs, EVP_PKEY *priv_key, const unsigned char *cert_pem,
    size_t cert_pem_len) {

    int result;
    unsigned char *sig;
    size_t sig_len = 0;


    // the certificate lets the client learn our public key and check it against the CA
    result = write_blob(hs->fd, cert_pem, cert_pem_len);
    if (result != SH_OK) {

        return result;

    }

    // signing the client's own nonce proves we hold the matching private key, right now
    sig = sign_message_pss(priv_key, hs->nonce, SH_NONCE_LEN, &sig_len);
    if (sig == NULL) {

        return SH_ERR_CRYPTO;

    }

    result = write_blob(hs->fd, sig, sig_len);

    free(sig);


    return result;

}


/**
 * Write a length-prefixed blob, waiting briefly if the socket buffer fills.
 *
 * Returns SH_OK on success, else negative error code.
 */
static int write_blob(int fd, const unsigned char *data, size_t len) {

    unsigned char prefix[SH_LEN_PREFIX];
    size_t offset = 0;


    put_u32(prefix, (uint32_t) len);

    // send the prefix and payload as one logical unit, offset spans both
    for (;;) {

        const unsigned char *src;
        ssize_t n;
        size_t remaining;


        if (offset < SH_LEN_PREFIX) {

            src = prefix + offset;
            remaining = SH_LEN_PREFIX - offset;

        } else if (offset < SH_LEN_PREFIX + len) {

            src = data + (offset - SH_LEN_PREFIX);
            remaining = len - (offset - SH_LEN_PREFIX);

        } else {

            return SH_OK;

        }

        n = send(fd, src, remaining, MSG_NOSIGNAL);

        if (n > 0) {

            offset += (size_t) n;
            continue;

        }

        if (n == -1 && errno == EINTR) {

            continue;

        }

        if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {

            struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };


            // a peer that will not drain within the timeout is treated as dead
            if (poll(&pfd, 1, SH_WRITE_TIMEOUT_MS) > 0) {

                continue;

            }

            return SH_ERR_IO;

        }

        return SH_ERR_IO;

    }

}


/* ===== FUNCTIONS ===== */

/**
 * Adopt a completed handshake as an established session.
 */
void sh_server_adopt(sh_session_t *session, const sh_handshake_t *hs) {

    if (session == NULL || hs == NULL) {

        return;

    }

    sh_session_init(session, hs->fd, hs->key);

    // hand over any bytes the client pipelined behind the wrapped key, they are the first record
    if (hs->rx_len > 0 && hs->rx_len <= sizeof(session->rx)) {

        memcpy(session->rx, hs->rx, hs->rx_len);
        session->rx_len = hs->rx_len;

    }

}


/**
 * Begin a handshake on a freshly accepted socket.
 */
void sh_server_init(sh_handshake_t *hs, int fd) {

    if (hs == NULL) {

        return;

    }

    memset(hs, 0, sizeof(*hs));

    hs->fd = fd;
    hs->state = SH_SRV_AWAIT_NONCE;

}


/**
 * Advance the handshake as far as the currently available bytes allow.
 *
 * Returns SH_OK once the session key is established, SH_AGAIN while more input is needed,
 * SH_CLOSED if the peer hung up, else negative error code.
 */
int sh_server_step(sh_handshake_t *hs, EVP_PKEY *priv_key, const unsigned char *cert_pem,
    size_t cert_pem_len) {

    const unsigned char *payload = NULL;
    uint32_t payload_len = 0;
    int result;


    if (hs == NULL || priv_key == NULL || cert_pem == NULL) {

        return SH_ERR_PROTOCOL;

    }

    switch (hs->state) {

        /* ===== AWAIT CLIENT NONCE ===== */

        case SH_SRV_AWAIT_NONCE:

            result = read_blob(hs->fd, hs->rx, sizeof(hs->rx), &hs->rx_len, &payload,
                &payload_len);
            if (result != SH_OK) {

                if (result < 0) {

                    hs->state = SH_SRV_FAILED;

                }

                return result;

            }

            // the nonce length is fixed, anything else is not a client we speak to
            if (payload_len != SH_NONCE_LEN) {

                hs->state = SH_SRV_FAILED;

                return SH_ERR_PROTOCOL;

            }

            memcpy(hs->nonce, payload, SH_NONCE_LEN);

            consume_blob(hs->rx, &hs->rx_len, payload_len);

            result = send_identity(hs, priv_key, cert_pem, cert_pem_len);
            if (result != SH_OK) {

                hs->state = SH_SRV_FAILED;

                return result;

            }

            hs->state = SH_SRV_AWAIT_KEY;

            // fall through, the wrapped key may already have arrived

            /* fallthrough */


        /* ===== AWAIT WRAPPED SESSION KEY ===== */

        case SH_SRV_AWAIT_KEY:

            result = read_blob(hs->fd, hs->rx, sizeof(hs->rx), &hs->rx_len, &payload,
                &payload_len);
            if (result != SH_OK) {

                if (result < 0) {

                    hs->state = SH_SRV_FAILED;

                }

                return result;

            }

            ; // empty statement to ignore statement warning
            unsigned char *unwrapped;
            size_t unwrapped_len = 0;


            unwrapped = rsa_decrypt_block(priv_key, payload, payload_len, &unwrapped_len, 1);
            if (unwrapped == NULL) {

                hs->state = SH_SRV_FAILED;

                return SH_ERR_CRYPTO;

            }

            // only a peer holding our public key could have produced a valid wrapping
            if (unwrapped_len != SH_KEY_LEN) {

                OPENSSL_cleanse(unwrapped, unwrapped_len);
                free(unwrapped);
                hs->state = SH_SRV_FAILED;

                return SH_ERR_PROTOCOL;

            }

            memcpy(hs->key, unwrapped, SH_KEY_LEN);

            OPENSSL_cleanse(unwrapped, unwrapped_len);
            free(unwrapped);

            // anything still buffered is the client's first request, sh_server_adopt carries it
            consume_blob(hs->rx, &hs->rx_len, payload_len);

            hs->state = SH_SRV_DONE;

            return SH_OK;


        /* ===== TERMINAL STATES ===== */

        case SH_SRV_DONE:

            return SH_OK;

        case SH_SRV_FAILED:

        default:

            return SH_ERR_STATE;

    }

}
