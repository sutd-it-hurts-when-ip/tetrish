#ifndef TETRISU_CONN_H
#define TETRISU_CONN_H

#include "libtetrissh/tetrissh.h"
#include "tetrisbrain.h"

/*
 * Client connection boundary.
 *
 * Owns the TCP socket and the secure session, and translates between gameplay intents and HTTTP
 * messages. Everything above this layer deals in snapshots and inputs, never in bytes.
 *
 * The server is authoritative: outbound inputs are requests, and the rendered board always comes
 * from a server pushed STATE frame rather than from local simulation.
 */
typedef struct {
    int is_open;
    int pending_garbage_rows;
    int has_pending_game_state;
    tb_snapshot_t pending_game_state;

    // transport and session state
    int fd;
    sh_session_t session;

    // identity assigned by the server at JOIN, echoed on every later request
    uint32_t player_id;
    uint32_t room_id;

    // pre-rendered request paths, rebuilt only when the room or player changes
    char room_path[64];
    char player_path[64];
} tetrisu_conn_t;

// Initializes client connection state.
void tetrisu_conn_init(tetrisu_conn_t *conn);

// Opens the connection: TCP connect, secure handshake, then JOIN the requested room.
// Server address, port, room and CA path come from the environment, matching how the daemons are
// configured. Returns 1 on success, 0 on failure.
int tetrisu_conn_open(tetrisu_conn_t *conn);

// Tears down the secure session and closes the socket.
void tetrisu_conn_close(tetrisu_conn_t *conn);

// True when connection is open.
int tetrisu_conn_is_open(const tetrisu_conn_t *conn);

// Serializes one gameplay input as an HTTTP request and sends it over the session.
// Returns 1 on success, 0 on failure.
int tetrisu_conn_send_input(tetrisu_conn_t *conn, tb_input_t input);

// Pops one pending incoming authoritative game snapshot into snapshot_out.
// Returns 1 when a snapshot is written, 0 when no snapshot is pending.
int tetrisu_conn_poll_game_state(tetrisu_conn_t *conn, tb_snapshot_t *snapshot_out);

// Pops one pending incoming server-side effect. Returns 1 when a value was written.
// Garbage is applied to the authoritative board on the server, so in remote mode it already shows
// up inside the next STATE frame and this reports nothing.
int tetrisu_conn_poll_garbage(tetrisu_conn_t *conn, int *rows_out);

#endif
