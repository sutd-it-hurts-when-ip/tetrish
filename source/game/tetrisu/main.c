#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <ncurses.h>

#include "conn.h"
#include "input.h"
#include "render.h"
#include "tetrisbrain.h"

// change : expose states to be edited.
static volatile sig_atomic_t g_should_stop = 0;

typedef enum {
	TETRISU_BACKEND_LOCAL_FALLBACK = 0,
	TETRISU_BACKEND_REMOTE_AUTHORITATIVE = 1,
} tetrisu_backend_mode_t;

// game state struct.
typedef struct {
	tetrisu_backend_mode_t backend_mode;
	tetrisu_conn_t conn;
	tb_snapshot_t snapshot;
	tb_game_t local_game;
} tetrisu_runtime_t;

static void handle_sigint(int signo)
{
	(void)signo;
	g_should_stop = 1;
}

static void tetrisu_sleep_frame(void)
{
	(void)napms(16);
}

static int phase_poll_input(tb_input_t *out, int *should_quit)
{
	if (!out || !should_quit) return 0;
	return tetrisu_read_input(out, should_quit);
}

static int phase_forward_input(tetrisu_runtime_t *runtime, tb_input_t in)
{
	if (!runtime) return 0;
	if (in == TB_INPUT_NONE) return 1;
	return tetrisu_conn_send_input(&runtime->conn, in);
}

static int runtime_uses_local_fallback(const tetrisu_runtime_t *runtime)
{
	if (!runtime) return 0;
	return runtime->backend_mode == TETRISU_BACKEND_LOCAL_FALLBACK;
}

static void phase_apply_input(tetrisu_runtime_t *runtime, tb_input_t in)
{
	if (!runtime) return;
	if (in == TB_INPUT_NONE) return;
	if (!runtime_uses_local_fallback(runtime)) return;
	tb_apply_input(&runtime->local_game, in);
}

static void phase_advance_simulation(tetrisu_runtime_t *runtime)
{
	if (!runtime) return;
	if (!runtime_uses_local_fallback(runtime)) return;
	tb_tick(&runtime->local_game);
}

static int refresh_snapshot_from_local_backend(tetrisu_runtime_t *runtime)
{
	if (!runtime) return 0;
	tb_snapshot(&runtime->local_game, &runtime->snapshot);
	return 1;
}

static int refresh_snapshot_from_remote_backend(tetrisu_runtime_t *runtime)
{
	if (!runtime) return 0;

	// In remote-authoritative mode, accept the latest snapshot pushed by conn.
	// No pending snapshot is non-fatal; the last rendered snapshot remains valid.
	(void)tetrisu_conn_poll_game_state(&runtime->conn, &runtime->snapshot);
	return 1;
}

static int phase_refresh_snapshot(tetrisu_runtime_t *runtime)
{
	if (!runtime) return 0;

	// backend mode --> server-authoritative swap explicit.
	switch (runtime->backend_mode)
	{
		case TETRISU_BACKEND_REMOTE_AUTHORITATIVE:
			return refresh_snapshot_from_remote_backend(runtime);

		case TETRISU_BACKEND_LOCAL_FALLBACK:
		default:
			return refresh_snapshot_from_local_backend(runtime);
	}
}

static void phase_render_snapshot(const tetrisu_runtime_t *runtime)
{
	if (!runtime) return;
	tetrisu_render_snapshot(&runtime->snapshot);
}

static int runtime_should_continue(const tetrisu_runtime_t *runtime)
{
	if (!runtime) return 0;
	if (g_should_stop) return 0;

	// in remote mode the server owns the game, so losing the session means there is nothing
	// left to render or send input to.
	if (runtime->backend_mode == TETRISU_BACKEND_REMOTE_AUTHORITATIVE &&
	    !tetrisu_conn_is_open(&runtime->conn)) {
		return 0;
	}

	// client loop should eventually depend on authoritative snapshot/backend state,
	// not directly on the local fallback game object.
	if (runtime->snapshot.game_over) return 0;
	return 1;
}

int main(void)
{
	// mark shutdown request and let the normal cleanup path tear down ncurses.
	// register SIGINT handler (ctrl C) here, invoke handle_sigint when sig recieved.
	// cuts the game loop short, allows for graceful shutdown
	(void)signal(SIGINT, handle_sigint);

	// a dropped peer must surface as an error on write, not kill the client outright
	(void)signal(SIGPIPE, SIG_IGN);

	tetrisu_runtime_t runtime;

	// zero the whole runtime up front. in remote mode the first snapshot arrives from the server,
	// so runtime.snapshot is read by runtime_should_continue before anything has written to it.
	memset(&runtime, 0, sizeof(runtime));

	runtime.backend_mode = TETRISU_BACKEND_LOCAL_FALLBACK;

	// conn owns the socket and the secure session
	tetrisu_conn_init(&runtime.conn);

	// offline mode is opt-in, so a failed connection is reported loudly rather than silently
	// degrading a networked demo into a single player game
	if (getenv("TETRISH_OFFLINE") != NULL) {
		puts("tetrisu: TETRISH_OFFLINE set, playing locally against libtetrisbrain");
	} else if (tetrisu_conn_open(&runtime.conn)) {
		runtime.backend_mode = TETRISU_BACKEND_REMOTE_AUTHORITATIVE;
	} else {
		fputs("tetrisu: could not reach the server. "
		      "set TETRISH_OFFLINE=1 to play locally instead\n", stderr);
		return 1;
	}

	// provide address of game struct and seed to init
	tb_game_init(&runtime.local_game, 42);

	puts("a/d left/right, s soft drop, w cw, z ccw, arrows supported, space hard drop, c hold, q quit");

	// local fallback backend still produces the snapshot, but render only consumes it.
	if (!phase_refresh_snapshot(&runtime)) {
		tetrisu_conn_close(&runtime.conn);
		fputs("tetrisu: failed to produce initial client snapshot\n", stderr);
		return 1;
	}
	phase_render_snapshot(&runtime);

	while (runtime_should_continue(&runtime))
	{
		// Phase 1: poll user input (non-blocking)
		tb_input_t in;
		int should_quit = 0;
		// read input and set input to in, should_quit to 1 if quit key pressed.
		if (!phase_poll_input(&in, &should_quit)) {
			break; // break if poll failure
		}
		// quit
		if (should_quit) {
			break;
		}
		// forward the input to connection layer
		if (!phase_forward_input(&runtime, in)) {
			break;
		}

		// Phase 2: local fallback until server-authoritative input path replaces it.
		phase_apply_input(&runtime, in);

		// Phase 3: advance deterministic simulation by one tick
		phase_advance_simulation(&runtime);

		// change: from poll input --> apply local input --> tick local game --> snapshot and render
		// to:
		// poll input, forward to conn layer, apply local fallback input, refresh client held snapshot, render
		// Phase 4: refresh client-held snapshot from current backend
		if (!phase_refresh_snapshot(&runtime)) {
			break;
		}

		// Phase 5: render current client snapshot
		phase_render_snapshot(&runtime);

		// Phase 6: frame pacing (~60 FPS)
		tetrisu_sleep_frame();
	}

	tetrisu_conn_close(&runtime.conn);
	tetrisu_render_shutdown();

	puts("Game ended.");
	return 0;
}
