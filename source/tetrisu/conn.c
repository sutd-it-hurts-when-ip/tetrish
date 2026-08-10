#include "conn.h"

// STUB

void tetrisu_conn_init(tetrisu_conn_t *conn)
{
	if (!conn) return;
	conn->is_open = 0;
	conn->pending_garbage_rows = 0;
}

int tetrisu_conn_open(tetrisu_conn_t *conn)
{
	if (!conn) return 0;
	conn->is_open = 1;
	return 1;
}

void tetrisu_conn_close(tetrisu_conn_t *conn)
{
	if (!conn) return;
	conn->is_open = 0;
}

int tetrisu_conn_is_open(const tetrisu_conn_t *conn)
{
	return (conn && conn->is_open) ? 1 : 0;
}

int tetrisu_conn_send_input(tetrisu_conn_t *conn, tb_input_t input)
{
	if (!conn || !conn->is_open) return 0;

	// Reserved for future transport serialization.
	(void)input;
	return 1;
}

int tetrisu_conn_poll_garbage(tetrisu_conn_t *conn, int *rows_out)
{
	if (!conn || !conn->is_open || !rows_out) return 0;
	if (conn->pending_garbage_rows <= 0) return 0;

	*rows_out = conn->pending_garbage_rows;
	conn->pending_garbage_rows = 0;
	return 1;
}
