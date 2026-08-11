#ifndef TETRISBRAIN_H
#define TETRISBRAIN_H

#include <stdint.h>

typedef enum {
    TB_PIECE_NONE    = 0,
    TB_PIECE_I       = 1,
    TB_PIECE_O       = 2,
    TB_PIECE_T       = 3,
    TB_PIECE_S       = 4,
    TB_PIECE_Z       = 5,
    TB_PIECE_J       = 6,
    TB_PIECE_L       = 7,
    TB_PIECE_GARBAGE = 8,
} tb_piece_type_t;

typedef struct {
    int row;
    int col;
} tb_cell_t;

typedef struct {
    uint8_t type;
    uint8_t rotation;
    int8_t  col;
    int8_t  row;
} tb_piece_pos_t;

typedef struct {
    uint64_t tick;
    uint32_t score;
    uint32_t lines_cleared;
    uint32_t level;
    uint32_t game_over;
    uint8_t board[20][10];
    tb_piece_pos_t current;
    tb_piece_pos_t ghost;
    tb_piece_pos_t hold;
    uint8_t next_pieces[3];
    uint8_t can_hold;
    uint8_t _pad[3];
} tb_snapshot_t;

typedef enum {
    TB_INPUT_NONE       = 0,
    TB_INPUT_LEFT       = 1,
    TB_INPUT_RIGHT      = 2,
    TB_INPUT_ROTATE_CW  = 3,
    TB_INPUT_ROTATE_CCW = 4,
    TB_INPUT_SOFT_DROP  = 5,
    TB_INPUT_HARD_DROP  = 6,
    TB_INPUT_HOLD       = 7,
} tb_input_t;

#define TB_BAG_SIZE 14

typedef struct {
    uint8_t board[20][10];

    tb_piece_type_t current_type;
    int current_rot;
    int current_col;
    int current_row;

    tb_piece_type_t hold_type;
    int can_hold;

    uint8_t bag[TB_BAG_SIZE];
    int bag_pos;

    uint64_t tick;
    uint32_t score;
    uint32_t lines_cleared;
    uint32_t level;
    uint32_t game_over;

    int lock_delay_counter;
    int lock_delay_max;

    int gravity_counter;
    int gravity_period;

    uint32_t rand_state;
} tb_game_t;

void tb_game_init(tb_game_t *g, uint32_t seed);
void tb_tick(tb_game_t *g);
void tb_apply_input(tb_game_t *g, tb_input_t input);
void tb_apply_garbage(tb_game_t *g, int rows);
void tb_snapshot(const tb_game_t *g, tb_snapshot_t *out);
void tb_peek_next_pieces(const tb_game_t *g, uint8_t out[3]);

int tb_piece_fits(const tb_game_t *g, tb_piece_type_t type, int rot, int col, int row);
int tb_ghost_row(const tb_game_t *g);

#endif
