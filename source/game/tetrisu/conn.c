#include "conn.h"

#include "common/project_dir.h"
#include "htttp.h"

#include <errno.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>


// how long to wait for the server to confirm a JOIN before giving up
#define JOIN_TIMEOUT_MS 5000

#define DEFAULT_CA_PATH "certs/ca.crt"
#define DEFAULT_PORT "6767"
#define DEFAULT_ROOM "1"
#define DEFAULT_SERVER "127.0.0.1"


/* ===== HELPER PROTOTYPES ===== */

static int await_join(tetrisu_conn_t *conn);
static int dial(const char *host, const char *port);
static const char *env_or(const char *name, const char *fallback);
static int resolve_ca_path(char *out, size_t out_size);
static int send_request(tetrisu_conn_t *conn, const htttp_request_t *req);


/* ===== HELPERS ===== */

/**
 * Block until the server answers the opening JOIN.
 *
 * The reply carries the player identity the server assigned, which every later request has to
 * echo. This is the one place the client waits, and it happens before the game loop starts.
 *
 * Returns 1 on success, else 0.
 */
static int await_join(tetrisu_conn_t *conn) {

    int elapsed = 0;
    unsigned char plain[SH_MAX_PLAIN];
    size_t plain_len = 0;
    htttp_response_t res;


    for (;;) {

        const char *header;
        int result;


        result = sh_recv(&conn->session, plain, sizeof(plain), &plain_len);

        if (result == SH_AGAIN) {

            struct pollfd pfd = { .fd = conn->fd, .events = POLLIN, .revents = 0 };


            if (poll(&pfd, 1, 200) == 0) {

                elapsed += 200;

                if (elapsed >= JOIN_TIMEOUT_MS) {

                    fprintf(stderr, "tetrisu: timed out waiting for the server to confirm JOIN\n");

                    return 0;

                }

            }

            continue;

        }

        if (result != SH_OK) {

            fprintf(stderr, "tetrisu: connection failed during JOIN (%s)\n",
                sh_strerror(result));

            return 0;

        }

        if (htttp_parse_response(plain, plain_len, &res) != HTTTP_ERR_NONE) {

            fprintf(stderr, "tetrisu: server sent a malformed reply to JOIN\n");

            return 0;

        }

        // anything other than 201 means the room refused us, report why
        if (res.status != HTTTP_CREATED) {

            fprintf(stderr, "tetrisu: server refused JOIN with %d %s\n", res.status,
                htttp_reason_phrase(res.status));

            return 0;

        }

        header = htttp_get_header(res.headers, res.header_count, "Player-Id");
        if (header == NULL) {

            fprintf(stderr, "tetrisu: server did not assign a player id\n");

            return 0;

        }

        conn->player_id = (uint32_t) strtoul(header, NULL, 10);

        // gameplay requests address a specific player, so build that path once
        snprintf(conn->player_path, sizeof(conn->player_path), "/room/%u/player/%u",
            conn->room_id, conn->player_id);


        return 1;

    }

}


/**
 * Open a blocking TCP connection to host:port.
 *
 * Returns a connected file descriptor on success, else -1.
 */
static int dial(const char *host, const char *port) {

    struct addrinfo *candidate;
    int fd = -1;
    struct addrinfo hints;
    struct addrinfo *results;


    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host, port, &hints, &results) != 0) {

        return -1;

    }

    // try each address the name resolved to
    for (candidate = results; candidate != NULL; candidate = candidate->ai_next) {

        fd = socket(candidate->ai_family, candidate->ai_socktype, candidate->ai_protocol);
        if (fd == -1) {

            continue;

        }

        if (connect(fd, candidate->ai_addr, candidate->ai_addrlen) == 0) {

            break;

        }

        close(fd);
        fd = -1;

    }

    freeaddrinfo(results);


    return fd;

}


/**
 * Read an environment variable, falling back to a default.
 */
static const char *env_or(const char *name, const char *fallback) {

    const char *value = getenv(name);


    return (value != NULL && value[0] != '\0') ? value : fallback;

}


/**
 * Build an absolute path to the CA certificate.
 *
 * The client may be started from any directory, so a relative path from the environment is
 * anchored to the project directory rather than the current one.
 *
 * Returns 1 on success, else 0.
 */
static int resolve_ca_path(char *out, size_t out_size) {

    const char *configured = env_or("CA_PATH", DEFAULT_CA_PATH);
    int len;
    char *project_dir;


    if (configured[0] == '/') {

        len = snprintf(out, out_size, "%s", configured);

        return (len > 0 && (size_t) len < out_size) ? 1 : 0;

    }

    project_dir = get_project_dir();
    if (project_dir == NULL) {

        return 0;

    }

    len = snprintf(out, out_size, "%s/%s", project_dir, configured);


    return (len > 0 && (size_t) len < out_size) ? 1 : 0;

}


/**
 * Serialise and send one request over the session.
 *
 * Returns 1 on success, else 0.
 */
static int send_request(tetrisu_conn_t *conn, const htttp_request_t *req) {

    unsigned char out[SH_MAX_PLAIN];
    size_t out_len = 0;


    if (htttp_serialise_request(req, out, sizeof(out), &out_len) != HTTTP_ERR_NONE) {

        return 0;

    }


    return sh_send(&conn->session, out, out_len) == SH_OK ? 1 : 0;

}


/* ===== FUNCTIONS ===== */

/**
 * Close the connection and wipe the session key.
 */
void tetrisu_conn_close(tetrisu_conn_t *conn) {

    if (conn == NULL || !conn->is_open) {

        return;

    }

    // tell the server we are going, best effort since we are closing regardless
    ; {

        htttp_request_t leave;
        char player_id[16];


        htttp_request_init(&leave, HTTTP_METHOD_LEAVE, conn->room_path);

        snprintf(player_id, sizeof(player_id), "%u", conn->player_id);
        htttp_set_header(leave.headers, &leave.header_count, "Player-Id", player_id);

        (void) send_request(conn, &leave);

    }

    sh_close(&conn->session);

    conn->is_open = 0;
    conn->fd = -1;

}


/**
 * Initialise connection state before anything is opened.
 */
void tetrisu_conn_init(tetrisu_conn_t *conn) {

    if (conn == NULL) {

        return;

    }

    memset(conn, 0, sizeof(*conn));

    conn->fd = -1;

}


/**
 * True when the connection is open.
 */
int tetrisu_conn_is_open(const tetrisu_conn_t *conn) {

    return (conn && conn->is_open) ? 1 : 0;

}


/**
 * Connect, run the secure handshake, and join a room.
 *
 * Returns 1 on success, else 0.
 */
int tetrisu_conn_open(tetrisu_conn_t *conn) {

    char ca_path[PATH_MAX];
    const char *host;
    htttp_request_t join;
    const char *port;
    int result;
    const char *room;


    if (conn == NULL) {

        return 0;

    }

    host = env_or("TETRISH_SERVER", DEFAULT_SERVER);
    port = env_or("LISTEN_PORT", DEFAULT_PORT);
    room = env_or("TETRISH_ROOM", DEFAULT_ROOM);

    conn->room_id = (uint32_t) strtoul(room, NULL, 10);
    snprintf(conn->room_path, sizeof(conn->room_path), "/room/%u", conn->room_id);

    if (!resolve_ca_path(ca_path, sizeof(ca_path))) {

        fprintf(stderr, "tetrisu: could not locate the CA certificate\n");

        return 0;

    }


    /* ===== TRANSPORT ===== */

    conn->fd = dial(host, port);
    if (conn->fd == -1) {

        fprintf(stderr, "tetrisu: could not connect to %s:%s\n", host, port);

        return 0;

    }


    /* ===== SECURE SESSION ===== */

    // blocking for the handshake, there is nothing else to do until it finishes
    result = sh_client_handshake(&conn->session, conn->fd, ca_path);
    if (result != SH_OK) {

        fprintf(stderr, "tetrisu: secure handshake with %s:%s failed (%s)\n", host, port,
            sh_strerror(result));

        close(conn->fd);
        conn->fd = -1;

        return 0;

    }

    // the game loop must never block on the socket, so switch over now
    if (sh_set_nonblocking(conn->fd) != SH_OK) {

        sh_close(&conn->session);
        conn->fd = -1;

        return 0;

    }

    conn->is_open = 1;


    /* ===== JOIN ===== */

    htttp_request_init(&join, HTTTP_METHOD_JOIN, conn->room_path);

    if (!send_request(conn, &join)) {

        fprintf(stderr, "tetrisu: failed to send JOIN\n");

        tetrisu_conn_close(conn);

        return 0;

    }

    if (!await_join(conn)) {

        sh_close(&conn->session);
        conn->is_open = 0;
        conn->fd = -1;

        return 0;

    }

    printf("tetrisu: joined room %u as player %u on %s:%s\n", conn->room_id, conn->player_id,
        host, port);


    return 1;

}


/**
 * Drain everything the server has sent and keep the most recent snapshot.
 *
 * Returns 1 when a snapshot was written to snapshot_out, else 0.
 */
int tetrisu_conn_poll_game_state(tetrisu_conn_t *conn, tb_snapshot_t *snapshot_out) {

    if (conn == NULL || !conn->is_open || snapshot_out == NULL) {

        return 0;

    }

    // read every message currently available, the freshest state is the one worth rendering
    for (;;) {

        htttp_request_t incoming;
        unsigned char plain[SH_MAX_PLAIN];
        size_t plain_len = 0;
        int result;


        result = sh_recv(&conn->session, plain, sizeof(plain), &plain_len);

        if (result == SH_AGAIN) {

            break;

        }

        // a dead or forged session cannot be rendered from, so stop trusting it
        if (result != SH_OK) {

            tetrisu_conn_close(conn);

            break;

        }

        // STATE arrives as a server originated request, responses to our own commands are
        // acknowledgements we do not need to act on
        if (htttp_parse_request(plain, plain_len, &incoming) != HTTTP_ERR_NONE ||
            incoming.method != HTTTP_METHOD_STATE) {

            continue;

        }

        if (htttp_decode_snapshot(incoming.body, incoming.body_len, &conn->pending_game_state)
            != HTTTP_ERR_NONE) {

            continue;

        }

        conn->has_pending_game_state = 1;

    }

    if (!conn->has_pending_game_state) {

        return 0;

    }

    *snapshot_out = conn->pending_game_state;
    conn->has_pending_game_state = 0;


    return 1;

}


/**
 * Pop a pending garbage event.
 *
 * Garbage is applied to the authoritative board by the server, so a remote client sees it arrive
 * inside the next STATE frame instead of through this channel.
 *
 * Returns 1 when a value was written, else 0.
 */
int tetrisu_conn_poll_garbage(tetrisu_conn_t *conn, int *rows_out) {

    if (conn == NULL || !conn->is_open || rows_out == NULL) {

        return 0;

    }

    if (conn->pending_garbage_rows <= 0) {

        return 0;

    }

    *rows_out = conn->pending_garbage_rows;
    conn->pending_garbage_rows = 0;


    return 1;

}


/**
 * Send one gameplay input to the server.
 *
 * Returns 1 on success, else 0.
 */
int tetrisu_conn_send_input(tetrisu_conn_t *conn, tb_input_t input) {

    const char *body = NULL;
    htttp_method_t method = HTTTP_METHOD_UNKNOWN;
    char player_id[16];
    htttp_request_t req;


    if (conn == NULL || !conn->is_open) {

        return 0;

    }

    // pressing nothing is not worth a round trip
    if (input == TB_INPUT_NONE) {

        return 1;

    }

    if (htttp_input_to_command(input, &method, &body) != HTTTP_ERR_NONE) {

        return 1;

    }

    htttp_request_init(&req, method, conn->player_path);

    snprintf(player_id, sizeof(player_id), "%u", conn->player_id);
    htttp_set_header(req.headers, &req.header_count, "Player-Id", player_id);
    htttp_set_header(req.headers, &req.header_count, "Content-Type",
        "application/tetris-command");

    if (body[0] != '\0' &&
        htttp_set_body(req.body, &req.body_len, body, strlen(body)) != HTTTP_ERR_NONE) {

        return 0;

    }


    return send_request(conn, &req);

}
