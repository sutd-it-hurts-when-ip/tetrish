#include "conn.h"

// STUB

void tetrisu_conn_init(tetrisu_conn_t *conn)
{
	if (!conn) return;
	conn->is_open = 0;
	conn->pending_garbage_rows = 0;
	conn->has_pending_game_state = 0;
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

int tetrisu_conn_poll_game_state(tetrisu_conn_t *conn, tb_snapshot_t *snapshot_out)
{
	if (!conn || !conn->is_open || !snapshot_out) return 0;
	if (!conn->has_pending_game_state) return 0;
	// Non-blocking read from socket/session
	// Decode complete STATE frame
	// write decoded snapshot into snapshot_out (or conn->pending_game_state)
	*snapshot_out = conn->pending_game_state;
	// clear after read
	conn->has_pending_game_state = 0;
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
