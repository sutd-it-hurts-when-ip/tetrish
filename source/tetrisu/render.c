#include <stdio.h>
#include <string.h>
#include <ncurses.h>

#include "render.h"
#include "ui_markup.h"

extern const tb_cell_t *get_piece_cells(tb_piece_type_t type, int rot);

static ui_template_t g_tpl;
static int g_tpl_loaded = 0;

static void ensure_template_loaded(void)
{
	if (g_tpl_loaded) return;

	ui_template_init(&g_tpl);
	if (!ui_template_load_from_file("ui/tetrisu.ui", &g_tpl))
	{
		g_tpl.count = 4;

		g_tpl.nodes[0].type = UI_NODE_TEXT;
		g_tpl.nodes[0].x = 0;
		g_tpl.nodes[0].y = 0;
		snprintf(g_tpl.nodes[0].text, sizeof(g_tpl.nodes[0].text),
			"tick={{tick}} score={{score}} lines={{lines}} level={{level}} hold={{hold}} can_hold={{can_hold}}");

		g_tpl.nodes[1].type = UI_NODE_BOX;
		g_tpl.nodes[1].x = 0;
		g_tpl.nodes[1].y = 1;
		g_tpl.nodes[1].w = 12;
		g_tpl.nodes[1].h = 22;

		g_tpl.nodes[2].type = UI_NODE_WIDGET;
		g_tpl.nodes[2].x = 1;
		g_tpl.nodes[2].y = 2;
		snprintf(g_tpl.nodes[2].widget_type, sizeof(g_tpl.nodes[2].widget_type), "grid");
		snprintf(g_tpl.nodes[2].widget_id, sizeof(g_tpl.nodes[2].widget_id), "board");

		g_tpl.nodes[3].type = UI_NODE_TEXT;
		g_tpl.nodes[3].x = 0;
		g_tpl.nodes[3].y = 23;
		snprintf(g_tpl.nodes[3].text, sizeof(g_tpl.nodes[3].text),
			"a/d left right | arrows too | s soft | w cw | q ccw | space hard | c hold | x quit");
	}

	g_tpl_loaded = 1;
}

static char cell_to_char(uint8_t cell)
{
	switch (cell)
	{
		case TB_PIECE_I: return 'I';
		case TB_PIECE_O: return 'O';
		case TB_PIECE_T: return 'T';
		case TB_PIECE_S: return 'S';
		case TB_PIECE_Z: return 'Z';
		case TB_PIECE_J: return 'J';
		case TB_PIECE_L: return 'L';
		case TB_PIECE_GARBAGE: return '#';
		case TB_PIECE_NONE:
		default:
			return '.';
	}
}

static int color_pair_for_piece(uint8_t cell)
{
	if (cell >= TB_PIECE_I && cell <= TB_PIECE_L) return (int)cell;
	if (cell == TB_PIECE_GARBAGE) return 8;
	return 0;
}

static int snapshot_piece_fits(const tb_snapshot_t *snap, uint8_t type, uint8_t rot, int col, int row)
{
	const tb_cell_t *cells = get_piece_cells((tb_piece_type_t)type, rot);
	for (int i = 0; i < 4; i++)
	{
		int rr = row + cells[i].row;
		int cc = col + cells[i].col;

		if (rr > 19) return 0;
		if (cc < 0 || cc > 9) return 0;
		if (rr >= 0 && snap->board[rr][cc] != 0) return 0;
	}

	return 1;
}

static int snapshot_ghost_row(const tb_snapshot_t *snap)
{
	int row = snap->current.row;
	while (snapshot_piece_fits(
		snap,
		snap->current.type,
		snap->current.rotation,
		snap->current.col,
		row + 1))
	{
		row++;
	}

	return row;
}

void tetrisu_render_snapshot(const tb_snapshot_t *snap)
{
	if (!snap) return;
	ensure_template_loaded();

	uint8_t frame[20][10];
	uint8_t ghost_mask[20][10];
	memset(ghost_mask, 0, sizeof(ghost_mask));
	for (int r = 0; r < 20; r++)
	{
		for (int c = 0; c < 10; c++)
		{
			frame[r][c] = snap->board[r][c];
		}
	}

	if (snap->current.type >= TB_PIECE_I && snap->current.type <= TB_PIECE_L)
	{
		int ghost_row = snapshot_ghost_row(snap);
		const tb_cell_t *cells = get_piece_cells((tb_piece_type_t)snap->current.type, snap->current.rotation);

		for (int i = 0; i < 4; i++)
		{
			int rr = ghost_row + cells[i].row;
			int cc = snap->current.col + cells[i].col;
			if (rr >= 0 && rr < 20 && cc >= 0 && cc < 10 && frame[rr][cc] == 0)
			{
				ghost_mask[rr][cc] = 1;
			}
		}
	}

	if (snap->current.type >= TB_PIECE_I && snap->current.type <= TB_PIECE_L)
	{
		const tb_cell_t *cells = get_piece_cells((tb_piece_type_t)snap->current.type, snap->current.rotation);
		for (int i = 0; i < 4; i++)
		{
			int rr = snap->current.row + cells[i].row;
			int cc = snap->current.col + cells[i].col;
			if (rr >= 0 && rr < 20 && cc >= 0 && cc < 10)
			{
				frame[rr][cc] = snap->current.type;
			}
		}
	}

	ui_bindings_t bind;
	ui_bindings_init(&bind);

	char nbuf[64];
	snprintf(nbuf, sizeof(nbuf), "%llu", (unsigned long long)snap->tick);
	(void)ui_bindings_set(&bind, "tick", nbuf);

	snprintf(nbuf, sizeof(nbuf), "%u", snap->score);
	(void)ui_bindings_set(&bind, "score", nbuf);

	snprintf(nbuf, sizeof(nbuf), "%u", snap->lines_cleared);
	(void)ui_bindings_set(&bind, "lines", nbuf);

	snprintf(nbuf, sizeof(nbuf), "%u", snap->level);
	(void)ui_bindings_set(&bind, "level", nbuf);

	snprintf(nbuf, sizeof(nbuf), "%u", (unsigned)snap->hold.type);
	(void)ui_bindings_set(&bind, "hold", nbuf);

	snprintf(nbuf, sizeof(nbuf), "%u", (unsigned)snap->can_hold);
	(void)ui_bindings_set(&bind, "can_hold", nbuf);

	ui_template_render(&g_tpl, &bind);

	int board_x = 1;
	int board_y = 2;
	(void)ui_template_find_widget(&g_tpl, "grid", "board", &board_x, &board_y);

	for (int r = 0; r < 20; r++)
	{
		for (int c = 0; c < 10; c++)
		{
			move(board_y + r, board_x + c);
			if (frame[r][c] != 0)
			{
				int cp = color_pair_for_piece(frame[r][c]);
				if (cp > 0) attron(COLOR_PAIR(cp) | A_BOLD);
				addch(cell_to_char(frame[r][c]));
				if (cp > 0) attroff(COLOR_PAIR(cp) | A_BOLD);
			}
			else if (ghost_mask[r][c])
			{
				attron(COLOR_PAIR(8) | A_DIM);
				addch('+');
				attroff(COLOR_PAIR(8) | A_DIM);
			}
			else
			{
				addch('.');
			}
		}
	}

	move(0, 0);
	refresh();
}

void tetrisu_render_shutdown(void)
{
	ui_markup_shutdown();
}
