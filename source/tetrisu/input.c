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
		case 'q': return TB_INPUT_ROTATE_CCW;

		// action
		case ' ': return TB_INPUT_HARD_DROP;
		case 'c': return TB_INPUT_HOLD;

		default:  return TB_INPUT_NONE;
	}
}

int tetrisu_read_input(tb_input_t *out)
{
	if (!out) return 0;
	*out = TB_INPUT_NONE;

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

	// quit policy is owned by input layer.
	if (tolower((unsigned char)ch) == 'x') return 0;

	*out = tetrisu_map_key(ch);
	return 1;
}
