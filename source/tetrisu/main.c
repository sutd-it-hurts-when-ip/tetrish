#include <stdio.h>
#include <ncurses.h>

#include "input.h"
#include "render.h"
#include "tetrisbrain.h"

static void tetrisu_sleep_frame(void)
{
	(void)napms(16);
}

int main(void)
{
    // init game state & snapshot
	tb_game_t game;
	tb_snapshot_t snap;

	// provide address of game struct and seed to init
	tb_game_init(&game, 42);

	puts("a/d left/right, s soft drop, w cw, q ccw, arrows supported, space hard drop, c hold, x quit");

	// Draw initial frame once to initialize ncurses and UI widgets.
	tb_snapshot(&game, &snap);
	tetrisu_render_snapshot(&snap);

	while (!game.game_over)
	{
		tb_input_t in;
		if (!tetrisu_read_input(&in)) { break; }

		if (in != TB_INPUT_NONE)
		{
			tb_apply_input(&game, in);
		}
		tb_tick(&game);

		tb_snapshot(&game, &snap);
		tetrisu_render_snapshot(&snap);

		// ~60 FPS loop so gravity progresses even without key presses.
		tetrisu_sleep_frame();
	}

	tetrisu_render_shutdown();

	puts("Game ended.");
	return 0;
}
