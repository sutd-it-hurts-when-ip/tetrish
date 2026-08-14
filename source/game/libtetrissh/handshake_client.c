#include "tetrissh.h"

#include <string.h>


/*
 * Client side of the handshake.
 *
 * The mirror of handshake_server.c, but written as straight-line blocking code. The client has
 * nothing else to do until the session exists, so there is no reason to complicate it with a state
 * machine. The socket is expected to be blocking here; the caller switches it to non-blocking once
 * the session is established and the game loop takes over.
 *
 * Verification order matters and is deliberate:
 *   1. the certificate must chain to the bundled CA          -> proves who we are talking to
 *   2. the signature over our own nonce must verify          -> proves they hold the private key
 *   3. only then is a session key generated and sent
 *
 * Wrapping the key before either check would hand a secret to an unauthenticated peer.
 */


/* ===== HELPER PROTOTYPES ===== */

static int read_blob(int fd, unsigned char **payload, size_t *payload_len);
static int write_blob(int fd, const unsigned char *data, size_t len);


/* ===== HELPERS ===== */

/**
 * Read one length-prefixed blob, blocking until it is complete.
 *
 * Returns SH_OK on success with a malloc'd payload the caller must free, else negative error code.
 */
static int read_blob(int fd, unsigned char **payload, size_t *payload_len) {

    unsigned char *body;
    uint64_t len;
    unsigned char *prefix;


    // read_bytes comes from the vendored PA2 helpers and reads exactly the requested count
    prefix = read_bytes(fd, SH_LEN_PREFIX);
    if (prefix == NULL) {

        return SH_ERR_IO;

    }

    len = ((uint64_t) prefix[0] << 24) | ((uint64_t) prefix[1] << 16) |
          ((uint64_t) prefix[2] << 8) | (uint64_t) prefix[3];

    free(prefix);

    // refuse an implausible blob rather than trying to allocate it
    if (len == 0 || len > SH_MAX_HANDSHAKE_BLOB) {

        return SH_ERR_TOO_LARGE;

    }

    body = read_bytes(fd, len);
    if (body == NULL) {

        return SH_ERR_IO;

    }

    *payload = body;
    *payload_len = (size_t) len;


    return SH_OK;

}


/**
 * Write one length-prefixed blob.
 *
 * Returns SH_OK on success, else SH_ERR_IO.
 */
static int write_blob(int fd, const unsigned char *data, size_t len) {

    unsigned char prefix[SH_LEN_PREFIX];


    prefix[0] = (unsigned char) (len >> 24);
    prefix[1] = (unsigned char) (len >> 16);
    prefix[2] = (unsigned char) (len >> 8);
    prefix[3] = (unsigned char) len;

    if (send_all(fd, prefix, SH_LEN_PREFIX) != 0) {

        return SH_ERR_IO;

    }

    if (send_all(fd, data, len) != 0) {

        return SH_ERR_IO;

    }


    return SH_OK;

}


/* ===== FUNCTIONS ===== */

/**
 * Run the full client handshake and establish a session.
 *
 * Returns SH_OK on success, else negative error code.
 */
int sh_client_handshake(sh_session_t *session, int fd, const char *ca_path) {

    X509 *cert = NULL;
    unsigned char *cert_pem = NULL;
    size_t cert_pem_len = 0;
    unsigned char key[SH_KEY_LEN];
    unsigned char nonce[SH_NONCE_LEN];
    EVP_PKEY *pub = NULL;
    int result;
    unsigned char *sig = NULL;
    size_t sig_len = 0;
    unsigned char *wrapped = NULL;
    size_t wrapped_len = 0;


    if (session == NULL || ca_path == NULL) {

        return SH_ERR_PROTOCOL;

    }


    /* ===== SEND NONCE ===== */

    if (RAND_bytes(nonce, SH_NONCE_LEN) != 1) {

        return SH_ERR_CRYPTO;

    }

    result = write_blob(fd, nonce, SH_NONCE_LEN);
    if (result != SH_OK) {

        return result;

    }


    /* ===== RECEIVE AND VERIFY CERTIFICATE ===== */

    result = read_blob(fd, &cert_pem, &cert_pem_len);
    if (result != SH_OK) {

        return result;

    }

    cert = load_cert_bytes(cert_pem, (int) cert_pem_len);

    free(cert_pem);

    if (cert == NULL) {

        return SH_ERR_CRYPTO;

    }

    // chain the certificate to the CA we shipped with, this is what stops impersonation
    if (verify_server_cert(cert, ca_path) != 1) {

        X509_free(cert);

        return SH_ERR_AUTH;

    }


    /* ===== VERIFY SIGNATURE OVER OUR NONCE ===== */

    result = read_blob(fd, &sig, &sig_len);
    if (result != SH_OK) {

        X509_free(cert);

        return result;

    }

    // a replayed signature from an old session cannot match the nonce we just invented
    if (verify_message_pss(cert, sig, sig_len, nonce, SH_NONCE_LEN) != 1) {

        free(sig);
        X509_free(cert);

        return SH_ERR_AUTH;

    }

    free(sig);


    /* ===== WRAP AND SEND SESSION KEY ===== */

    if (generate_session_key(key) != 0) {

        X509_free(cert);

        return SH_ERR_CRYPTO;

    }

    // the public key is taken from the verified certificate, never from anything unauthenticated
    pub = X509_get_pubkey(cert);
    if (pub == NULL) {

        OPENSSL_cleanse(key, sizeof(key));
        X509_free(cert);

        return SH_ERR_CRYPTO;

    }

    wrapped = rsa_encrypt_block(pub, key, SH_KEY_LEN, &wrapped_len, 1);

    EVP_PKEY_free(pub);
    X509_free(cert);

    if (wrapped == NULL) {

        OPENSSL_cleanse(key, sizeof(key));

        return SH_ERR_CRYPTO;

    }

    result = write_blob(fd, wrapped, wrapped_len);

    free(wrapped);

    if (result != SH_OK) {

        OPENSSL_cleanse(key, sizeof(key));

        return result;

    }


    /* ===== ESTABLISH ===== */

    sh_session_init(session, fd, key);

    OPENSSL_cleanse(key, sizeof(key));


    return SH_OK;

}
