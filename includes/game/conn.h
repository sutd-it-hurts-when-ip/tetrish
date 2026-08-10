#ifndef CONN_H
#define CONN_H

#include "tetrisbrain.h"

typedef struct {
    int is_open;
    int pending_garbage_rows;
} tetrisu_conn_t;

// Initializes local connection state (no network in minimal rebuild).
void tetrisu_conn_init(tetrisu_conn_t *conn);

// Opens/closes the connection abstraction.
int tetrisu_conn_open(tetrisu_conn_t *conn);
void tetrisu_conn_close(tetrisu_conn_t *conn);

// True when connection is open.
int tetrisu_conn_is_open(const tetrisu_conn_t *conn);

// Sends local player input through the connection layer (no-op in stub).
int tetrisu_conn_send_input(tetrisu_conn_t *conn, tb_input_t input);

// Pops one pending incoming garbage event. Returns 1 when value written.
int tetrisu_conn_poll_garbage(tetrisu_conn_t *conn, int *rows_out);

#endif
