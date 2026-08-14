#include "htttp.h"

#include <string.h>


/*
 * Wire encoding of a game snapshot.
 *
 * Every field is written out individually in big-endian order rather than copying the struct as a
 * block. The struct contains explicit padding and its layout is decided by the compiler, so a raw
 * copy would tie the protocol to one architecture and one build. Doing it field by field costs a
 * few lines and makes the encoding independent of both.
 *
 * Layout, 240 bytes total:
 *   tick            8
 *   score           4
 *   lines_cleared   4
 *   level           4
 *   game_over       4
 *   board         200   (20 rows of 10 cells)
 *   current         4   (type, rotation, col, row)
 *   ghost           4
 *   hold            4
 *   next_pieces     3
 *   can_hold        1
 */

#define BOARD_ROWS 20
#define BOARD_COLS 10
#define PIECE_POS_LEN 4


/* ===== HELPER PROTOTYPES ===== */

static uint32_t get_u32(const unsigned char *buf);
static uint64_t get_u64(const unsigned char *buf);
static void get_piece_pos(const unsigned char *buf, tb_piece_pos_t *pos);
static void put_piece_pos(unsigned char *buf, const tb_piece_pos_t *pos);
static void put_u32(unsigned char *buf, uint32_t value);
static void put_u64(unsigned char *buf, uint64_t value);


/* ===== HELPERS ===== */

/**
 * Read a big-endian 32-bit value.
 */
static uint32_t get_u32(const unsigned char *buf) {

    return ((uint32_t) buf[0] << 24) | ((uint32_t) buf[1] << 16) |
           ((uint32_t) buf[2] << 8) | (uint32_t) buf[3];

}


/**
 * Read a big-endian 64-bit value.
 */
static uint64_t get_u64(const unsigned char *buf) {

    return ((uint64_t) get_u32(buf) << 32) | (uint64_t) get_u32(buf + 4);

}


/**
 * Read a piece position.
 */
static void get_piece_pos(const unsigned char *buf, tb_piece_pos_t *pos) {

    pos->type = buf[0];
    pos->rotation = buf[1];

    // col and row are signed, a piece may sit above the board at row -1
    pos->col = (int8_t) buf[2];
    pos->row = (int8_t) buf[3];

}


/**
 * Write a piece position.
 */
static void put_piece_pos(unsigned char *buf, const tb_piece_pos_t *pos) {

    buf[0] = pos->type;
    buf[1] = pos->rotation;
    buf[2] = (unsigned char) pos->col;
    buf[3] = (unsigned char) pos->row;

}


/**
 * Write a big-endian 32-bit value.
 */
static void put_u32(unsigned char *buf, uint32_t value) {

    buf[0] = (unsigned char) (value >> 24);
    buf[1] = (unsigned char) (value >> 16);
    buf[2] = (unsigned char) (value >> 8);
    buf[3] = (unsigned char) value;

}


/**
 * Write a big-endian 64-bit value.
 */
static void put_u64(unsigned char *buf, uint64_t value) {

    put_u32(buf, (uint32_t) (value >> 32));
    put_u32(buf + 4, (uint32_t) value);

}


/* ===== FUNCTIONS ===== */

/**
 * Decode a snapshot from its wire form.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_TRUNCATED if the buffer is too short.
 */
int htttp_decode_snapshot(const unsigned char *buf, size_t len, tb_snapshot_t *out) {

    size_t offset = 0;


    if (buf == NULL || out == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    if (len < HTTTP_SNAPSHOT_LEN) {

        return HTTTP_ERR_TRUNCATED;

    }

    memset(out, 0, sizeof(*out));


    /* ===== SCALARS ===== */

    out->tick = get_u64(buf + offset);
    offset += 8;

    out->score = get_u32(buf + offset);
    offset += 4;

    out->lines_cleared = get_u32(buf + offset);
    offset += 4;

    out->level = get_u32(buf + offset);
    offset += 4;

    out->game_over = get_u32(buf + offset);
    offset += 4;


    /* ===== BOARD ===== */

    for (int row = 0; row < BOARD_ROWS; row++) {

        memcpy(out->board[row], buf + offset, BOARD_COLS);
        offset += BOARD_COLS;

    }


    /* ===== PIECES ===== */

    get_piece_pos(buf + offset, &out->current);
    offset += PIECE_POS_LEN;

    get_piece_pos(buf + offset, &out->ghost);
    offset += PIECE_POS_LEN;

    get_piece_pos(buf + offset, &out->hold);
    offset += PIECE_POS_LEN;

    memcpy(out->next_pieces, buf + offset, sizeof(out->next_pieces));
    offset += sizeof(out->next_pieces);

    out->can_hold = buf[offset];


    return HTTTP_ERR_NONE;

}


/**
 * Encode a snapshot into its wire form.
 *
 * Returns HTTTP_ERR_NONE on success, else HTTTP_ERR_NO_SPACE if the buffer is too small.
 */
int htttp_encode_snapshot(const tb_snapshot_t *snap, unsigned char *out, size_t out_size,
    size_t *out_len) {

    size_t offset = 0;


    if (snap == NULL || out == NULL || out_len == NULL) {

        return HTTTP_ERR_MALFORMED;

    }

    if (out_size < HTTTP_SNAPSHOT_LEN) {

        return HTTTP_ERR_NO_SPACE;

    }


    /* ===== SCALARS ===== */

    put_u64(out + offset, snap->tick);
    offset += 8;

    put_u32(out + offset, snap->score);
    offset += 4;

    put_u32(out + offset, snap->lines_cleared);
    offset += 4;

    put_u32(out + offset, snap->level);
    offset += 4;

    put_u32(out + offset, snap->game_over);
    offset += 4;


    /* ===== BOARD ===== */

    for (int row = 0; row < BOARD_ROWS; row++) {

        memcpy(out + offset, snap->board[row], BOARD_COLS);
        offset += BOARD_COLS;

    }


    /* ===== PIECES ===== */

    put_piece_pos(out + offset, &snap->current);
    offset += PIECE_POS_LEN;

    put_piece_pos(out + offset, &snap->ghost);
    offset += PIECE_POS_LEN;

    put_piece_pos(out + offset, &snap->hold);
    offset += PIECE_POS_LEN;

    memcpy(out + offset, snap->next_pieces, sizeof(snap->next_pieces));
    offset += sizeof(snap->next_pieces);

    out[offset] = snap->can_hold;
    offset += 1;

    *out_len = offset;


    return HTTTP_ERR_NONE;

}
