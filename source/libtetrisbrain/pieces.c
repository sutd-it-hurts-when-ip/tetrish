// database
// not really
// lookup table for tetris blocks

#include <stdint.h>
#include "tetrisbrain.h" //tb_piece_type_t, tb_cell_t

// [type][rot][cell][row,col] << tb_cell_t
// static - can't be accessed outside. const - can't be modified. Since this lookup table should be constnat.
static const tb_cell_t PIECE_CELLS[8][4][4] = { // 8 pieces, 4 rotations, 4 blocks per tetromino, one tb_cell_t per block
    // garbage. zero initalize the whole [4][4], so its valid.
    {
        { {0, 0} },
    },
    // I
    {
        // ---------------------
        {{1,0},{1,1},{1,2},{1,3}},
        // standing up
        {{0,2},{1,2},{2,2},{3,2}},
        {{2,0},{2,1},{2,2},{2,3}},
        {{0,1},{1,1},{2,1},{3,1}},
    },
    // fat tetromino
    {
        // fat from all angles
        {{0,1},{0,2},{1,1},{1,2}},
        {{0,1},{0,2},{1,1},{1,2}},
        {{0,1},{0,2},{1,1},{1,2}},
        {{0,1},{0,2},{1,1},{1,2}},
    },
    // T
    {
        // updown T
        {{0,1},{1,0},{1,1},{1,2}},
        // T pointed right
        {{0,0},{1,0},{1,1},{2,0}},
        // T
        {{1,0},{1,1},{1,2},{2,1}},
        // T pointed left
        {{0,1},{1,0},{1,1},{2,1}},
    },
    // staircase facing right
    {
        // staircase facing right
        {{0,1},{0,2},{1,0},{1,1}},
        // start, down 1, right 1, down 1 again.
        {{0,1},{1,1},{1,2},{2,2}},
        // staircase facing right, shifted down a row
        {{1,1},{1,2},{2,0},{2,1}},
        // start, down 1, left 1, down 1 again. But start 1 row lower.
        {{0,0},{1,0},{1,1},{2,1}},
    },
    // staircase facing left
    {
        // read above
        {{0,0},{0,1},{1,1},{1,2}},
        // read above
        {{0,2},{1,1},{1,2},{2,1}},
        {{1,0},{1,1},{2,1},{2,2}},
        {{0,1},{1,0},{1,1},{2,0}},
    },
    // mirror L
    {
        // laying down facing right
        {{0,0},{1,0},{1,1},{1,2}},
        // handstand mirror L
        {{0,1},{0,2},{1,1},{2,1}},
        // start, right, right, down
        {{1,0},{1,1},{1,2},{2,2}},
        // mirror L
        {{0,1},{1,1},{2,0},{2,1}},
    },
    // real L
    {
        // above but mirrored
        {{0,2},{1,0},{1,1},{1,2}},
        // real L
        {{0,1},{1,1},{2,1},{2,2}},
        {{1,0},{1,1},{1,2},{2,0}},
        {{0,0},{0,1},{1,1},{2,1}},
    },
};

// * in front of function name --> function returns a pointer to the efirst tb_cell_t struct of the 4 cells.
// still need to iterate thru all 4 cells btw
// const : cannot modify value pointed at thru pointer.
const tb_cell_t *get_piece_cells(tb_piece_type_t type, int rot)
{
    // cast type
    int t = (int)type;
    // check if valid type & rot, else just return nothing (garbage in garbage out)
    if (t < 0 || t > 7) t = 0;
    if (rot < 0 || rot > 3) rot = 0;
    
    return PIECE_CELLS[t][rot];
}
// so apparently wall kicks are a thing. Idk, I don't play Tetris. But let's implement a function that does it anyway
// kick tables from https://tetris.fandom.com/wiki/Super_Rotation_System
static const tb_cell_t JLSTZ_KICKS[4][2][5] =
{
    {
        // CW 0->1
        {{0,0},{0,-1},{-1,-1},{2,0},{2,-1}},
        // CCW 0->3
        {{0,0},{0,1},{-1,1},{2,0},{2,1}}
    },
    {
        // CW 1->2
        {{0,0},{0,1},{1,1},{-2,0},{-2,1}},
        // CCW 1->0
        {{0,0},{0,1},{1,1},{-2,0},{-2,1}}
    },
    {
        // CW 2->3
        {{0,0},{0,1},{-1,1},{2,0},{2,1}},
        // CCW 2->1
        {{0,0},{0,-1},{-1,-1},{2,0},{2,-1}}
    },
    {
        // CW 3->0
        {{0,0},{0,-1},{1,-1},{-2,0},{-2,-1}},
        // CCW 3->2
        {{0,0},{0,-1},{1,-1},{-2,0},{-2,-1}}
    }
};

// larger bounding box, different kick table. I don't really know why, but
// source: https://tetris.fandom.com/wiki/Super_Rotation_System
static const tb_cell_t I_KICKS[4][2][5] =
{
    {
        // CW 0->1
        {{0,0},{0,-2},{0,1},{1,-2},{-2,1}},
        // CCW 0->3
        {{0,0},{0,-1},{0,2},{-2,-1},{1,2}}
    },
    {
        // CW 1->2
        {{0,0},{0,-1},{0,2},{-2,-1},{1,2}},
        // CCW 1->0
        {{0,0},{0,2},{0,-1},{-1,2},{2,-1}}
    },
    {
        // CW 2->3
        {{0,0},{0,2},{0,-1},{-1,2},{2,-1}},
        // CCW 2->1
        {{0,0},{0,1},{0,-2},{2,1},{-1,-2}}
    },
    {
        // CW 3->0
        {{0,0},{0,1},{0,-2},{2,1},{-1,-2}},
        // CCW 3->2
        {{0,0},{0,-2},{0,1},{1,-2},{-2,1}}
    }
};

// fatromino has no legs to kick with
static const tb_cell_t ZERO_KICKS[5] =
{
    {0,0},{0,0},{0,0},{0,0},{0,0}
};

// returns a pointer to array of 5 tb_cell_t (coordinate) structs, which are wall kick offsets to try
const tb_cell_t *get_wall_kicks(tb_piece_type_t type, int from_rot, int to_rot)
{
    // from-rot and to-rot expected to be 0-3. Can handle > 3, but not -ve. Shouldn't be passing -ve anyway.
    int direction = 1; // default to anti-clockwise
    if (to_rot == (from_rot + 1) % 4) direction = 0; // erm actually it's clockwise

    // skinny block
    if (type == TB_PIECE_I)
    {
        return I_KICKS[from_rot][direction];
    }

    // fat block
    if (type == TB_PIECE_O)
    {
        return ZERO_KICKS;
    }

    // normal block
    return JLSTZ_KICKS[from_rot][direction];
}
