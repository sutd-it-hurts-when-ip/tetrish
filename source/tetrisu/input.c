// adapt input

#include <ctype.h>
#include <ncurses.h>

#include "input.h"

tb_input_t tetrisu_map_key(int ch)
{
	// set key to lowercase & cast
	int key = tolower((unsigned char)ch);

	switch (key)
	{
		// movement
		case 'a': return TB_INPUT_LEFT;
		case 'd': return TB_INPUT_RIGHT;
		case 's': return TB_INPUT_SOFT_DROP;

		// rotation
		case 'w': return TB_INPUT_ROTATE_CW;
		case 'z': return TB_INPUT_ROTATE_CCW;

		// action
		case ' ': return TB_INPUT_HARD_DROP;
		case 'c': return TB_INPUT_HOLD;

		default:  return TB_INPUT_NONE;
	}
}

int tetrisu_read_input(tb_input_t *out, int *should_quit)
{
	if (!out || !should_quit) return 0;
	*out = TB_INPUT_NONE;
	*should_quit = 0;

	int ch = getch();
	if (ch == ERR) return 1;

	if (ch == KEY_LEFT) {
		*out = TB_INPUT_LEFT;
		return 1;
	}
	if (ch == KEY_RIGHT) {
		*out = TB_INPUT_RIGHT;
		return 1;
	}
	if (ch == KEY_DOWN) {
		*out = TB_INPUT_SOFT_DROP;
		return 1;
	}
	if (ch == KEY_UP) {
		*out = TB_INPUT_ROTATE_CW;
		return 1;
	}

	// emit quit as explicit control signal; loop policy lives in main.
	if (tolower((unsigned char)ch) == 'q') {
		*should_quit = 1;
		return 1;
	}

	*out = tetrisu_map_key(ch);
	return 1;
}
