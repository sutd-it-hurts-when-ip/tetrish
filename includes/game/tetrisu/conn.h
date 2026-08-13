#ifndef CONN_H
#define CONN_H

#include "tetrisbrain.h"

typedef struct {
    int is_open;
    int pending_garbage_rows;
    int has_pending_game_state;
    tb_snapshot_t pending_game_state;
} tetrisu_conn_t;

// Initializes client connection state.
// Current implementation is a stub; future versions should also own transport/session state.
void tetrisu_conn_init(tetrisu_conn_t *conn);

// Opens/closes the client connection abstraction.
// In the final client this boundary should handle TCP + secure session setup/teardown.
int tetrisu_conn_open(tetrisu_conn_t *conn);
void tetrisu_conn_close(tetrisu_conn_t *conn);

// True when connection is open.
int tetrisu_conn_is_open(const tetrisu_conn_t *conn);

// Sends local player input through the connection layer.
// Stub implementation is a no-op; final version should serialize outward requests here.
int tetrisu_conn_send_input(tetrisu_conn_t *conn, tb_input_t input);

// Pops one pending incoming authoritative game snapshot into snapshot_out.
// Returns 1 when a snapshot is written, 0 when no snapshot is pending.
int tetrisu_conn_poll_game_state(tetrisu_conn_t *conn, tb_snapshot_t *snapshot_out);

// Pops one pending incoming server-side effect/event. Returns 1 when value written.
// Current stub only exposes pending garbage rows, but this is where incoming gameplay effects start.
int tetrisu_conn_poll_garbage(tetrisu_conn_t *conn, int *rows_out);

#endif
