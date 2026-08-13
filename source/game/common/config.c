#include "common/config.h"

#define DEFAULT_CA_PATH "certs/ca.crt"
#define DEFAULT_CERT_PATH "certs/server.crt"
#define DEFAULT_KEY_PATH "certs/server.key"
#define DEFAULT_LISTEN_PORT 6767
#define DEFAULT_LOG_IPC "/tetrislogd"
#define DEFAULT_LOG_PATH "log/tetris.log"


/* ===== HELPER PROTOTYPES ===== */

static void load_env(char *out, size_t out_size, const char *env_name, const char *fallback);


/* ===== HELPERS ===== */

/**
 * Load value of environment variable to *out, falling back to *fallback value.
 */
static void load_env(char *out, size_t out_size, const char *env_name, const char *fallback) {

    const char *value;


    // get value of environment variable
    value = getenv(env_name);

    // copy over value of environment variable if found, else fallback value
    snprintf(out, out_size, "%s", value != NULL ? value : fallback);

}


/* ===== FUNCTIONS ===== */

void load_config(config_t *config) {

    const char *value;
    char *endptr;
    long port;


    /* ===== LISTEN_PORT ===== */

    value = getenv("LISTEN_PORT");
    port = DEFAULT_LISTEN_PORT;

    if (value != NULL) {

        long parsed = strtol(value, &endptr, 10);

        // reject anything that isn't a clean, in-range port number
        if (*endptr != '\0' || parsed < 1 || parsed > 65535) {

            fprintf(stderr, 
                "[!] config: invalid LISTEN_PORT '%s', using default %d\n", value, 
                DEFAULT_LISTEN_PORT);

        } else {

            port = parsed;

        }

    }

    config->listen_port = (uint16_t) port;


    // load remaining environment variables not requiring explicit validation
    load_env(config->ca_path, sizeof(config->ca_path), "CA_PATH", 
        DEFAULT_CA_PATH);
    load_env(config->cert_path, sizeof(config->cert_path), "CERT_PATH", 
        DEFAULT_CERT_PATH);
    load_env(config->key_path, sizeof(config->key_path), "KEY_PATH", 
        DEFAULT_KEY_PATH);
    load_env(config->log_ipc, sizeof(config->log_ipc), "LOG_IPC", 
        DEFAULT_LOG_IPC);
    load_env(config->log_path, sizeof(config->log_path), "LOG_PATH", 
        DEFAULT_LOG_PATH);

}
