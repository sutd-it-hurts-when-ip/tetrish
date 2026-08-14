#include "tetrisbrain.h"
#include <string.h>
#include <stdbool.h>

extern const tb_cell_t *get_piece_cells(tb_piece_type_t type, int rot);
extern uint32_t rand_next(uint32_t *state);
extern void refill_bag(tb_game_t *g);

// ensure game struct empty at the start
// set a deterministic seed (so we can test same seq. of pieces)
// default values. change later 
void tb_game_init(tb_game_t *g, uint32_t seed)
{
    if (!g) return;
    // memset --> set all bytes of g to 0, size g.
    memset(g, 0, sizeof(*g)); // clear game struct

    // init
    g->rand_state = (seed != 0) ? seed : 12345u; // is equal to (*g).rand_state...
    // go to struct g, dereference pointer, access rand_state, assign value. 
    g->lock_delay_max = 10;
    g->gravity_period = 30;
    g->hold_type = TB_PIECE_NONE;
    g->can_hold = 1;

    // seed the opening bag. the memset above zeroed bag[] and bag_pos, and draw_from_bag only
    // refills once bag_pos reaches TB_BAG_SIZE, so without this the first 14 draws hand back
    // TB_PIECE_NONE and no piece spawns. tetrisu hid this by ticking at frame rate, but at a
    // slower tick it shows up as a long dead board at the start of every game.
    refill_bag(g);
}

// build snapshot
// g --> current game state
// out --> destination snapshot object to be copied into. Used for rendering etc
void tb_snapshot(const tb_game_t *g, tb_snapshot_t *out)
{
    if (!g || !out) return; // null ptr check
    memset(out, 0, sizeof(*out)); // clear snapshot

    out->tick = g->tick;
    out->score = g->score;
    out->lines_cleared = g->lines_cleared;
    out->level = g->level;
    out->game_over = g->game_over;

    // uint8_t : unsigned 8 bit integer, so 0-255.
    // copy to destination (out->board) from source (g->board) for size g->board.
    // basically just copy
    memcpy(out->board, g->board, sizeof(g->board));
    out->current.type = (uint8_t)g->current_type;
    out->current.rotation = (uint8_t)g->current_rot;
    // we set row and col as signed integers as pieces can be above the board.
    out->current.col = (int8_t)g->current_col;
    out->current.row = (int8_t)g->current_row;

    // include ghost in snapshot so renderer/network consumers don't recalculate game logic differently.
    // this keeps libtetrisbrain as the single source of truth for where the piece would land.
    if (g->current_type >= TB_PIECE_I && g->current_type <= TB_PIECE_L) {
        out->ghost.type = (uint8_t)g->current_type;
        out->ghost.rotation = (uint8_t)g->current_rot;
        out->ghost.col = (int8_t)g->current_col;
        out->ghost.row = (int8_t)tb_ghost_row(g);
    }

    out->hold.type = (uint8_t)g->hold_type;
    out->can_hold = (uint8_t)g->can_hold;
    // expose next queue from engine state too, for same reason as ghost.
    // callers (ui, replay, net sync) should read this directly instead of rebuilding bag previews themselves.
    tb_peek_next_pieces(g, out->next_pieces);
}

// collision detection
// check if I put the piece at row, col with rotation rot, is it legal?
// we added rot and col and row to check if the piece can fit in the given pos and rot without
// changing the game state. Check first, then apply changes if valid.
// we'll be calling this a lot - gravity ticks, movement, rotation, hard drop etc.
// maybe optimise if we got time later. I don't think it's necessary though.
int tb_piece_fits(const tb_game_t *g, tb_piece_type_t type, int rot, int col, int row)
{
    // const tb_game_t *g: pointer to constant tb_game_t struct. const = cannot modify struct thru this pointer.
    // tb_piece_type_t : which tetrominoe, the rest are self explanatory
    const tb_cell_t *cells = get_piece_cells(type, rot); // get the cells of the piece in the given rotation
    for (int i = 0; i < 4; i++)
    {
        // for each block of the tetromino,
        int r = row + cells[i].row;
        int c = col + cells[i].col;
        if (r > 19) return 0; // if row below board
        if (c < 0 || c > 9) return 0; // if col outside board

        // if row is on board and cell is occupied.
        // we only check for collision if row is on board, as we allow pieces to spawn above board, and
        // if they are above board, they won't collide with anything anyway.
        // checking r>=0 first also ensures we don't access g->board with a negative r index
        // which would cause a crash
        if (r >= 0 && g->board[r][c] != 0) return 0; 

    }
    return 1; // valid
}

// ghost row
// don't duplicate logic. one source of truth.
// max iterations = 20 x 4 blocks anyway. not a big deal.

int tb_ghost_row(const tb_game_t *g)
{
    // r = current row 
    int r = g->current_row;
    // if piece can fit in the next row, keep going. Drop piece down until it can't fit anymore.
    while (tb_piece_fits(g, g->current_type, g->current_rot, g->current_col, r + 1)) { r++; }
    // return last valid pos
    return r;
}

// static functions in C are basically private
// removed static because I'm lazy
void lock_piece(tb_game_t *g)
{
    // const: *cells (the integers that cells points to) cannot be modified via declared pointer 
    // we are getting address of the piece cells from a dict based on current piece & rot.
    // [2] in declaration: cells pointer points to array of 2 integers. (row and col)
    const tb_cell_t *cells = get_piece_cells(g->current_type, g->current_rot); // implementation in pieces.c

    // for each block of the tetromino (remember that each tetromino has exactly 4 blocks)
    for (int i = 0; i < 4; i++)
    {
        // get row and col, and iterate through: [[row1, col1], [row2, col2], [row3, col3], [row4, col4]]
        // defined in pieces.c, if we mistakenly go to i=5, we access memory outside of array, which
        // returns garbage. 
        int r = g->current_row + cells[i].row;
        int c = g->current_col + cells[i].col;
        // if row and col within board, then
        if (r >= 0 && r < 20 && c >= 0 && c < 10)
        {
            // modify the board (using the pointer to game struct g) to set cell to current piece type 
            g->board[r][c] = g->current_type;
        }
    }
}

// removed static because I'm lazy
int clear_lines(tb_game_t *g)
{
    int cleared = 0;
    // bottom up - scan from bottom to top row..
    for (int r = 19; r >= 0; r--)
    {
        // C 
        int full = 1; // row is full until it's not
        for (int c = 0; c < 10; c++)
        {
            if (g->board[r][c] == 0) // if any cell is empty, row is not full
            {
                full = 0;
                break; // no need to check rest of row
            }
        }

        if (full)
        {
            // for each row above full row, copy it down one row.
            // bottom up so we don't overwrite rows we haven't copied from yet.
            for (int ar = r; ar > 0; ar--)
            {
                for (int c = 0; c < 10; c++)
                {
                    // copy down
                    g->board[ar][c] = g->board[ar - 1][c];
                }
            }

            for (int c = 0; c < 10; c++)
            {
                g->board[0][c] = 0; // clear top row
            }

            cleared++; // add to cleared count (for scoring / garbage)
            
            r++; // recheck index since new row dropped into it.
        }
    }
    return cleared;
}

// removed static because I'm lazy
void update_score(tb_game_t *g, int lines_cleared)
{
    if (lines_cleared > 4) lines_cleared = 4; // shouldn't matter but just in case.
    // scoring: 1 line = 100, 2 lines = 300, 3 lines = 500, 4 lines = 800
    // static const - create table ONCE, no changes allowed.
    static const int score_table[5] = {0, 100, 300, 500, 800};
    // add to score
    g->score += score_table[lines_cleared] * (g->level + 1); // score multiplier
    g->lines_cleared += lines_cleared;
    g->level = g->lines_cleared / 10; // level up every 10 lines cleared
}

// removed static because I'm lazy
void update_gravity(tb_game_t *g)
{
    // gravity period decreases with level, but not below 1 tick per cell drop.
    // can change later. Apparently garbage lines affect it too.
    g->gravity_period = 30 - g->level*5;
    if (g->gravity_period < 1) g->gravity_period = 1;
}

void tb_apply_garbage(tb_game_t *g, int rows)
{
    if (!g || rows <= 0) return; // quick check
    if (rows > 20) rows = 20;

    // shift board up by rows
    // top-down is fine this time since we're shifting up.
    for (int r = 0; r < 20 - rows; r++)
    {
        for (int c = 0; c < 10; c++)
        {
            g->board[r][c] = g->board[r + rows][c];
        }
    }

    // fill bottom rows with garbage
    for (int r = 20 - rows; r < 20; r++)
    {
        // deterministic hole placement so multiplayer clients stay in sync.
        int garbage_col = (int)(rand_next(&g->rand_state) % 10u);
        for (int c = 0; c < 10; c++)
        {
            g->board[r][c] = (c == garbage_col) ? 0 : TB_PIECE_GARBAGE;
        }
    }
}

