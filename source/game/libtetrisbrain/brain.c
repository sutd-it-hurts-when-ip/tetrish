#include <string.h>
#include "tetrisbrain.h" // ?

#define TB_BAG_SIZE 14

extern const tb_cell_t *get_wall_kicks(tb_piece_type_t type, int from_rot, int to_rot);
extern int tb_piece_fits(const tb_game_t *g, tb_piece_type_t type, int rot, int col, int row);
extern int tb_ghost_row(const tb_game_t *g);
extern void lock_piece(tb_game_t *g);
extern int clear_lines(tb_game_t *g);
extern void update_score(tb_game_t *g, int lines_cleared);
extern void update_gravity(tb_game_t *g);

uint32_t rand_next(uint32_t *state)
{
    if (!state) return 0;

    // xorshift algorithm for deterministic & fast rng
    uint32_t x = (*state != 0) ? *state : 12345u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

// not static: tb_game_init in board.c seeds the opening bag through this.
void refill_bag(tb_game_t *g)
{
    // Rebuild piece queue with new random order of pieces
    // TB_BAG_SIZE = 14, creates 2 new 7-bags (2 copies of each piece type) & shuffle later (1-7, exclude 0 (garbage) and 8)
    for (int i = 0; i < TB_BAG_SIZE; i++)
    {
        // i % 7 cycles 0..6, then +1 maps to 1..7 (the playable tetromino types).
        // So this produces exactly 1 2 3 4 5 6 7 1 2 3 4 5 6 7. Shuffled later. 
        g->bag[i] = (i % 7) + 1;
    }

    // for each bag (2, 14/7)
    for (int base = 0; base < TB_BAG_SIZE; base += 7)
    {
        // loop backwards for each bag
        for (int i = 6; i > 0; i--)
        {
            // use xorshift to pick a random element to swap to
            int j = rand_next(&g->rand_state) % (i + 1);
            
            // for each element in the array, swap
            uint8_t temp = g->bag[base + i];
            g->bag[base + i] = g->bag[base + j];
            g->bag[base + j] = temp;
        }
    }

    // Reset read cursor so the next draw starts at the first shuffled item.
    g->bag_pos = 0;
}

static tb_piece_type_t draw_from_bag(tb_game_t *g)
{
    // if not pointing to a game struct, return TB PIECE NONE
    if (!g) return TB_PIECE_NONE;

    // If bag empty / exhausted, refill
    if (g->bag_pos < 0 || g->bag_pos >= TB_BAG_SIZE)
    {
        refill_bag(g);
    }

    // return next piece and increment bag pos, casted to piece type
    tb_piece_type_t out = (tb_piece_type_t)g->bag[g->bag_pos];
    g->bag_pos++;

    return out;
}

void tb_peek_next_pieces(const tb_game_t *g, uint8_t out[3])
{
    if (!out) return;

    for (int i = 0; i < 3; i++) {
        out[i] = (uint8_t)TB_PIECE_NONE;
    }
    if (!g) return;

    // Copy state so preview generation never mutates the live game.
    tb_game_t preview = *g;
    for (int i = 0; i < 3; i++) {
        out[i] = (uint8_t)draw_from_bag(&preview);
    }
}
// summon tetrominoe
static void spawn_piece(tb_game_t *g)
{
    // basic check / if game is already over, don't spawn another piece
    if (!g || g->game_over) return;

    // get next piece, set piece rot
    g->current_type = draw_from_bag(g);
    g->current_rot = 0;

    // set spawn pos
    g->current_col = 3;
    g->current_row = -1;

    g->can_hold = 1;
    // adjustment window before locking
    g->lock_delay_counter = 0;

    // game over check
    if (!tb_piece_fits(g, g->current_type, g->current_rot, g->current_col, g->current_row))
    {
        g->game_over = 1;
    }
}

static void hard_drop_and_resolve(tb_game_t *g)
{
    // check
    if (!g || g->game_over) return;

    // active piece straight to ghost pos. drop pos already calculated by ghost row anyway
    g->current_row = tb_ghost_row(g);

    // lock it
    lock_piece(g);

    // potential line clear --> score update + grav upate
    int lines = clear_lines(g);
    update_score(g, lines);
    update_gravity(g);

    // next piece
    spawn_piece(g);
}

static int piece_is_grounded(const tb_game_t *g)
{
    if (!g || g->game_over) return 0;
    return !tb_piece_fits(g, g->current_type, g->current_rot, g->current_col, g->current_row + 1);
}

static int try_move(tb_game_t *g, int dcol, int drow)
{
    // check
    if (!g || g->game_over) return 0;

    // calculate next pos
    int next_col = g->current_col + dcol;

    int next_row = g->current_row + drow;

    // check if next pos valid. If not, return 0 (invalid)
    if (!tb_piece_fits(g, g->current_type, g->current_rot, next_col, next_row))
    {
        return 0;
    }

    // if valid, apply
    g->current_col = next_col;
    g->current_row = next_row;

    // Reset lock delay only if the piece is airborne after movement.
    // If still grounded, keep current lock timer so stalling inputs cannot
    // prevent lock forever.
    if (!piece_is_grounded(g)) {
        g->lock_delay_counter = 0;
    }
    return 1;
}

static int try_rotate(tb_game_t *g, int delta_rot)
{
    // all game state writes should be done on a single thread.
    if (!g || g->game_over) return 0;

    // calculate next rot (0-3)
    int from_rot = g->current_rot;
    int to_rot = (from_rot + delta_rot + 4) % 4;

    // read-only wallkick table (safe for concurrent access).
    const tb_cell_t *kicks = get_wall_kicks(g->current_type, from_rot, to_rot);

    // look for legal wallkick pos
    for (int i = 0; i < 5; i++)
    {
        int next_row = g->current_row + kicks[i].row;
        int next_col = g->current_col + kicks[i].col;

        if (!tb_piece_fits(g, g->current_type, to_rot, next_col, next_row))
        {
            // if the piece doesn't fit, skip to the next offset.
            continue;
        }

        // if legal, apply new position and rotation
        g->current_rot = to_rot;
        g->current_col = next_col;
        g->current_row = next_row;

        // Same anti-stall rule as movement: only reset when airborne.
        if (!piece_is_grounded(g)) {
            g->lock_delay_counter = 0;
        }
        return 1;
    }

    return 0;
}

// main input handler
void tb_apply_input(tb_game_t *g, tb_input_t input)
{
    // check
    if (!g || g->game_over) return;

    // which key
    switch (input)
    {
        case TB_INPUT_LEFT:
            (void)try_move(g, -1, 0);
            break;

        case TB_INPUT_RIGHT:
            (void)try_move(g, 1, 0);
            break;

        case TB_INPUT_SOFT_DROP:
            (void)try_move(g, 0, 1);
            break;

        case TB_INPUT_ROTATE_CW:
            (void)try_rotate(g, 1);
            break;

        case TB_INPUT_ROTATE_CCW:
            (void)try_rotate(g, -1);
            break;

        case TB_INPUT_HARD_DROP:
            hard_drop_and_resolve(g);
            break;

        case TB_INPUT_HOLD:
            // only can swap held once
            if (!g->can_hold) break;

            // if nothing in hold slot
            if (g->hold_type == TB_PIECE_NONE)
            {
                // set held piece to current piece and spawn new piece
                g->hold_type = g->current_type;
                spawn_piece(g);
            }
            else
            {
                // Sswap
                tb_piece_type_t tmp = g->current_type;
                g->current_type = g->hold_type;
                g->hold_type = tmp;

                // spawn held piece 
                g->current_rot = 0;
                g->current_col = 3;
                g->current_row = -1;
                g->lock_delay_counter = 0;

                // game over check
                if (!tb_piece_fits(g, g->current_type, g->current_rot, g->current_col, g->current_row))
                {
                    g->game_over = 1;
                }
            }

            // after swapping, cannot hold again
            g->can_hold = 0;
            break;

        case TB_INPUT_NONE:
        default:
            break;
    }
}

void tb_tick(tb_game_t *g)
{
    // check
    if (!g || g->game_over) return;

    // tick
    g->tick++;

    // game's first tick. game state initialized with current type as TB_PIECE NONE
    if (g->current_type == TB_PIECE_NONE)
    {
        spawn_piece(g);
        return;
    }

    // gravity - separate tick counter controls auto-fall cadence.
    // Lock delay is handled separately below so grounded pieces lock in frame time,
    // not only on sparse gravity ticks.
    g->gravity_counter++;

    if (g->gravity_counter >= g->gravity_period)
    {
        g->gravity_counter = 0;

        // On gravity ticks, try to move down one row.
        // If this succeeds, the piece is airborne and lock delay stays reset.
        if (try_move(g, 0, 1)) { return; }
    }

    // at this point, either gravity hasn't acted, or piece is grounded.
    // If there is still space below, piece is not grounded.
    if (tb_piece_fits(g, g->current_type, g->current_rot, g->current_col, g->current_row + 1))
    {
        // piece isn't grounded, so reset lock delay counter.
        g->lock_delay_counter = 0;
        return;
    }

    // now we know piece is Grounded.
    // Grounded: advance lock delay every frame.
    g->lock_delay_counter++;
    if (g->lock_delay_counter < g->lock_delay_max) { return; }

    // lock delay counter exceeded & piece grounded. Lock piece, clear lines etc etc
    lock_piece(g);
    int lines = clear_lines(g);
    update_score(g, lines);
    update_gravity(g);
    spawn_piece(g);
}