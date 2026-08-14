#include "unity.h"
#include "htttp.h"

#include <string.h>


/* ===== FIXTURES ===== */

static htttp_request_t req;
static htttp_response_t res;
static unsigned char buf[HTTTP_MAX_FRAME];
static size_t buf_len;


void setUp(void) {

    memset(&req, 0, sizeof(req));
    memset(&res, 0, sizeof(res));
    memset(buf, 0, sizeof(buf));
    buf_len = 0;

}


void tearDown(void) {

}


/* ===== HELPERS ===== */

/**
 * Parse a request written as a plain C string literal.
 */
static int parse_req(const char *raw) {

    return htttp_parse_request((const unsigned char *) raw, strlen(raw), &req);

}


/* ===== REQUEST PARSING ===== */

static void test_parse_minimal_request(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, parse_req("JOIN /room/7 HTTTP/1.0\r\n\r\n"));
    TEST_ASSERT_EQUAL_INT(HTTTP_METHOD_JOIN, req.method);
    TEST_ASSERT_EQUAL_STRING("/room/7", req.path);
    TEST_ASSERT_EQUAL_UINT(0, req.header_count);
    TEST_ASSERT_EQUAL_UINT(0, req.body_len);

}


static void test_parse_request_with_headers_and_body(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, parse_req(
        "MOVE /room/7/player/3 HTTTP/1.0\r\n"
        "Player-Id: 3\r\n"
        "Content-Type: application/tetris-command\r\n"
        "Content-Length: 4\r\n"
        "\r\n"
        "LEFT"));

    TEST_ASSERT_EQUAL_INT(HTTTP_METHOD_MOVE, req.method);
    TEST_ASSERT_EQUAL_UINT(3, req.header_count);
    TEST_ASSERT_EQUAL_STRING("3", htttp_get_header(req.headers, req.header_count, "Player-Id"));
    TEST_ASSERT_EQUAL_UINT(4, req.body_len);
    TEST_ASSERT_EQUAL_MEMORY("LEFT", req.body, 4);

}


static void test_header_lookup_is_case_insensitive(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, parse_req(
        "START /room/1 HTTTP/1.0\r\nPlayer-Id: 9\r\n\r\n"));

    // header names are case insensitive, so every spelling must resolve
    TEST_ASSERT_EQUAL_STRING("9", htttp_get_header(req.headers, req.header_count, "player-id"));
    TEST_ASSERT_EQUAL_STRING("9", htttp_get_header(req.headers, req.header_count, "PLAYER-ID"));

}


static void test_value_whitespace_is_stripped(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, parse_req(
        "START /room/1 HTTTP/1.0\r\nPlayer-Id:    42\r\n\r\n"));

    TEST_ASSERT_EQUAL_STRING("42", htttp_get_header(req.headers, req.header_count, "Player-Id"));

}


/* ===== REQUEST REJECTION ===== */

static void test_reject_unknown_method(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_METHOD, parse_req("DELETE /room/7 HTTTP/1.0\r\n\r\n"));

}


static void test_reject_wrong_version(void) {

    // plain HTTP must not be mistaken for HTTTP
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_VERSION, parse_req("JOIN /room/7 HTTP/1.1\r\n\r\n"));

}


static void test_reject_missing_request_line_parts(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req("JOIN\r\n\r\n"));
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req("JOIN /room/7\r\n\r\n"));

}


static void test_reject_unterminated_headers(void) {

    // no blank line, so the header section never ends
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req(
        "JOIN /room/7 HTTTP/1.0\r\nPlayer-Id: 3\r\n"));

}


static void test_reject_header_without_colon(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req(
        "JOIN /room/7 HTTTP/1.0\r\nPlayerId 3\r\n\r\n"));

}


static void test_reject_body_without_content_length(void) {

    // an undeclared body is exactly the ambiguity request smuggling relies on
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req(
        "MOVE /room/7/player/3 HTTTP/1.0\r\n\r\nLEFT"));

}


static void test_reject_content_length_mismatch(void) {

    // declared longer than delivered
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_TRUNCATED, parse_req(
        "MOVE /room/7/player/3 HTTTP/1.0\r\nContent-Length: 99\r\n\r\nLEFT"));

    // declared shorter than delivered, trailing bytes must not be ignored
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req(
        "MOVE /room/7/player/3 HTTTP/1.0\r\nContent-Length: 2\r\n\r\nLEFT"));

}


static void test_reject_non_numeric_content_length(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req(
        "MOVE /room/7/player/3 HTTTP/1.0\r\nContent-Length: abc\r\n\r\nLEFT"));

}


static void test_oversize_body_maps_to_413(void) {

    char raw[HTTTP_MAX_BODY + 256];
    int err;


    // declare a body larger than the parser will ever buffer
    snprintf(raw, sizeof(raw), "MOVE /room/7/player/3 HTTTP/1.0\r\nContent-Length: %d\r\n\r\n",
        HTTTP_MAX_BODY + 1);

    err = parse_req(raw);

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_TOO_LARGE, err);
    TEST_ASSERT_EQUAL_INT(HTTTP_PAYLOAD_TOO_LARGE, htttp_error_to_status(err));

}


static void test_oversize_frame_maps_to_413(void) {

    int err;


    // claim more bytes than the protocol frame ceiling allows
    err = htttp_parse_request(buf, HTTTP_MAX_FRAME + 1, &req);

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_TOO_LARGE, err);
    TEST_ASSERT_EQUAL_INT(HTTTP_PAYLOAD_TOO_LARGE, htttp_error_to_status(err));

}


static void test_reject_overlong_path(void) {

    char raw[HTTTP_MAX_PATH + 64];
    char path[HTTTP_MAX_PATH + 16];


    memset(path, 'x', sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';

    snprintf(raw, sizeof(raw), "JOIN /%s HTTTP/1.0\r\n\r\n", path);

    // truncating a path would silently change which room is addressed
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, parse_req(raw));

}


static void test_reject_too_many_headers(void) {

    char raw[2048];
    size_t offset;


    offset = (size_t) snprintf(raw, sizeof(raw), "JOIN /room/7 HTTTP/1.0\r\n");

    for (int i = 0; i < HTTTP_MAX_HEADERS + 2; i++) {

        offset += (size_t) snprintf(raw + offset, sizeof(raw) - offset, "X-Pad-%d: v\r\n", i);

    }

    snprintf(raw + offset, sizeof(raw) - offset, "\r\n");

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NO_SPACE, parse_req(raw));

}


/* ===== ROUND TRIPS ===== */

static void test_request_round_trip(void) {

    htttp_request_t decoded;


    htttp_request_init(&req, HTTTP_METHOD_DROP, "/room/12/player/4");
    htttp_set_header(req.headers, &req.header_count, "Player-Id", "4");
    htttp_set_header(req.headers, &req.header_count, "Content-Type",
        "application/tetris-command");
    htttp_set_body(req.body, &req.body_len, "HARD", 4);

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE,
        htttp_serialise_request(&req, buf, sizeof(buf), &buf_len));

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, htttp_parse_request(buf, buf_len, &decoded));

    TEST_ASSERT_EQUAL_INT(HTTTP_METHOD_DROP, decoded.method);
    TEST_ASSERT_EQUAL_STRING("/room/12/player/4", decoded.path);
    TEST_ASSERT_EQUAL_UINT(4, decoded.body_len);
    TEST_ASSERT_EQUAL_MEMORY("HARD", decoded.body, 4);
    TEST_ASSERT_EQUAL_STRING("4", htttp_get_header(decoded.headers, decoded.header_count,
        "Player-Id"));

}


static void test_response_round_trip_and_auto_date(void) {

    htttp_response_t decoded;


    htttp_response_init(&res, HTTTP_CREATED);
    htttp_set_header(res.headers, &res.header_count, "Player-Id", "9");

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE,
        htttp_serialise_response(&res, buf, sizeof(buf), &buf_len));

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, htttp_parse_response(buf, buf_len, &decoded));

    TEST_ASSERT_EQUAL_INT(HTTTP_CREATED, decoded.status);
    TEST_ASSERT_EQUAL_STRING("Created", decoded.reason);

    // the specification requires Date on every response, so it is stamped automatically
    TEST_ASSERT_NOT_NULL(htttp_get_header(decoded.headers, decoded.header_count, "Date"));

}


static void test_serialiser_recomputes_content_length(void) {

    htttp_request_t decoded;


    htttp_request_init(&req, HTTTP_METHOD_MOVE, "/room/1/player/1");

    // a caller supplied length that disagrees with the body must not reach the wire
    htttp_set_header(req.headers, &req.header_count, "Content-Length", "999");
    htttp_set_body(req.body, &req.body_len, "LEFT", 4);

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE,
        htttp_serialise_request(&req, buf, sizeof(buf), &buf_len));

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, htttp_parse_request(buf, buf_len, &decoded));
    TEST_ASSERT_EQUAL_STRING("4", htttp_get_header(decoded.headers, decoded.header_count,
        "Content-Length"));

}


static void test_serialise_refuses_small_buffer(void) {

    unsigned char tiny[8];


    htttp_request_init(&req, HTTTP_METHOD_JOIN, "/room/7");

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NO_SPACE,
        htttp_serialise_request(&req, tiny, sizeof(tiny), &buf_len));

}


static void test_set_header_replaces_existing(void) {

    htttp_request_init(&req, HTTTP_METHOD_JOIN, "/room/7");

    htttp_set_header(req.headers, &req.header_count, "Player-Id", "1");
    htttp_set_header(req.headers, &req.header_count, "Player-Id", "2");

    // replacing must not append a duplicate
    TEST_ASSERT_EQUAL_UINT(1, req.header_count);
    TEST_ASSERT_EQUAL_STRING("2", htttp_get_header(req.headers, req.header_count, "Player-Id"));

}


/* ===== PATH PARSING ===== */

static void test_parse_room_path(void) {

    uint32_t room = 0;


    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, htttp_parse_room_path("/room/42", &room));
    TEST_ASSERT_EQUAL_UINT(42, room);

}


static void test_reject_bad_room_paths(void) {

    uint32_t room = 0;


    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_parse_room_path("/room/", &room));
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_parse_room_path("/rooms/1", &room));
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_parse_room_path("/room/1x", &room));

    // a player path is not a room path, the extra segment must not be ignored
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_parse_room_path("/room/1/player/2", &room));

}


static void test_parse_player_path(void) {

    uint32_t player = 0;
    uint32_t room = 0;


    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE,
        htttp_parse_player_path("/room/12/player/34", &room, &player));
    TEST_ASSERT_EQUAL_UINT(12, room);
    TEST_ASSERT_EQUAL_UINT(34, player);

}


/* ===== SNAPSHOT CODEC ===== */

static void test_snapshot_round_trip(void) {

    tb_snapshot_t decoded;
    size_t len = 0;
    tb_snapshot_t snap;


    memset(&snap, 0, sizeof(snap));

    snap.tick = 0x0102030405060708ULL;
    snap.score = 123456;
    snap.lines_cleared = 42;
    snap.level = 7;
    snap.game_over = 1;
    snap.can_hold = 1;

    // fill the board with a recognisable pattern
    for (int row = 0; row < 20; row++) {

        for (int col = 0; col < 10; col++) {

            snap.board[row][col] = (uint8_t) ((row * 10 + col) % 9);

        }

    }

    snap.current.type = TB_PIECE_T;
    snap.current.rotation = 2;
    snap.current.col = 4;

    // a spawning piece sits above the board, so this field must survive as a negative number
    snap.current.row = -1;

    snap.ghost.type = TB_PIECE_T;
    snap.ghost.row = 19;
    snap.hold.type = TB_PIECE_I;
    snap.next_pieces[0] = TB_PIECE_O;
    snap.next_pieces[1] = TB_PIECE_S;
    snap.next_pieces[2] = TB_PIECE_Z;

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE,
        htttp_encode_snapshot(&snap, buf, sizeof(buf), &len));
    TEST_ASSERT_EQUAL_UINT(HTTTP_SNAPSHOT_LEN, len);

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, htttp_decode_snapshot(buf, len, &decoded));

    TEST_ASSERT_EQUAL_UINT64(snap.tick, decoded.tick);
    TEST_ASSERT_EQUAL_UINT32(snap.score, decoded.score);
    TEST_ASSERT_EQUAL_UINT32(snap.lines_cleared, decoded.lines_cleared);
    TEST_ASSERT_EQUAL_UINT32(snap.level, decoded.level);
    TEST_ASSERT_EQUAL_UINT32(snap.game_over, decoded.game_over);
    TEST_ASSERT_EQUAL_UINT8(snap.can_hold, decoded.can_hold);
    TEST_ASSERT_EQUAL_MEMORY(snap.board, decoded.board, sizeof(snap.board));
    TEST_ASSERT_EQUAL_INT8(-1, decoded.current.row);
    TEST_ASSERT_EQUAL_UINT8(TB_PIECE_T, decoded.current.type);
    TEST_ASSERT_EQUAL_UINT8(2, decoded.current.rotation);
    TEST_ASSERT_EQUAL_INT8(19, decoded.ghost.row);
    TEST_ASSERT_EQUAL_UINT8(TB_PIECE_I, decoded.hold.type);
    TEST_ASSERT_EQUAL_MEMORY(snap.next_pieces, decoded.next_pieces, 3);

}


static void test_snapshot_encoding_is_big_endian(void) {

    size_t len = 0;
    tb_snapshot_t snap;


    memset(&snap, 0, sizeof(snap));
    snap.tick = 1;
    snap.score = 0x11223344;

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE,
        htttp_encode_snapshot(&snap, buf, sizeof(buf), &len));

    // most significant byte first, regardless of host byte order
    TEST_ASSERT_EQUAL_UINT8(0x00, buf[0]);
    TEST_ASSERT_EQUAL_UINT8(0x01, buf[7]);
    TEST_ASSERT_EQUAL_UINT8(0x11, buf[8]);
    TEST_ASSERT_EQUAL_UINT8(0x22, buf[9]);
    TEST_ASSERT_EQUAL_UINT8(0x33, buf[10]);
    TEST_ASSERT_EQUAL_UINT8(0x44, buf[11]);

}


static void test_snapshot_rejects_short_buffer(void) {

    tb_snapshot_t decoded;
    size_t len = 0;
    tb_snapshot_t snap;


    memset(&snap, 0, sizeof(snap));

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NO_SPACE,
        htttp_encode_snapshot(&snap, buf, HTTTP_SNAPSHOT_LEN - 1, &len));

    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_TRUNCATED,
        htttp_decode_snapshot(buf, HTTTP_SNAPSHOT_LEN - 1, &decoded));

}


/* ===== INPUT CODEC ===== */

static void test_every_input_round_trips_through_commands(void) {

    static const tb_input_t inputs[] = {
        TB_INPUT_LEFT, TB_INPUT_RIGHT, TB_INPUT_ROTATE_CW, TB_INPUT_ROTATE_CCW,
        TB_INPUT_SOFT_DROP, TB_INPUT_HARD_DROP, TB_INPUT_HOLD
    };


    for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); i++) {

        const char *body = NULL;
        tb_input_t decoded = TB_INPUT_NONE;
        htttp_method_t method = HTTTP_METHOD_UNKNOWN;


        TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE,
            htttp_input_to_command(inputs[i], &method, &body));

        TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, htttp_command_to_input(method,
            (const unsigned char *) body, strlen(body), &decoded));

        TEST_ASSERT_EQUAL_INT(inputs[i], decoded);

    }

}


static void test_reject_bad_command_bodies(void) {

    tb_input_t decoded = TB_INPUT_NONE;


    // right method, wrong verb
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_command_to_input(HTTTP_METHOD_MOVE,
        (const unsigned char *) "UP", 2, &decoded));

    // verb belongs to a different method
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_command_to_input(HTTTP_METHOD_ROTATE,
        (const unsigned char *) "LEFT", 4, &decoded));

    // empty body
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_command_to_input(HTTTP_METHOD_MOVE,
        (const unsigned char *) "", 0, &decoded));

    // a body longer than any valid verb must not overflow the compare buffer
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED, htttp_command_to_input(HTTTP_METHOD_MOVE,
        (const unsigned char *) "LEFTLEFTLEFTLEFTLEFT", 20, &decoded));

}


static void test_input_none_has_no_wire_form(void) {

    const char *body = NULL;
    htttp_method_t method = HTTTP_METHOD_UNKNOWN;


    // pressing nothing must never produce a request
    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_MALFORMED,
        htttp_input_to_command(TB_INPUT_NONE, &method, &body));

}


/* ===== STATUS MAPPING ===== */

static void test_reason_phrases(void) {

    TEST_ASSERT_EQUAL_STRING("OK", htttp_reason_phrase(HTTTP_OK));
    TEST_ASSERT_EQUAL_STRING("Created", htttp_reason_phrase(HTTTP_CREATED));
    TEST_ASSERT_EQUAL_STRING("Forbidden", htttp_reason_phrase(HTTTP_FORBIDDEN));
    TEST_ASSERT_EQUAL_STRING("Payload Too Large", htttp_reason_phrase(HTTTP_PAYLOAD_TOO_LARGE));
    TEST_ASSERT_EQUAL_STRING("Too Many Requests", htttp_reason_phrase(HTTTP_TOO_MANY_REQUESTS));

}


static void test_error_to_status_mapping(void) {

    TEST_ASSERT_EQUAL_INT(HTTTP_BAD_REQUEST, htttp_error_to_status(HTTTP_ERR_MALFORMED));
    TEST_ASSERT_EQUAL_INT(HTTTP_BAD_REQUEST, htttp_error_to_status(HTTTP_ERR_METHOD));
    TEST_ASSERT_EQUAL_INT(HTTTP_BAD_REQUEST, htttp_error_to_status(HTTTP_ERR_VERSION));
    TEST_ASSERT_EQUAL_INT(HTTTP_PAYLOAD_TOO_LARGE, htttp_error_to_status(HTTTP_ERR_TOO_LARGE));

}


static void test_date_is_rfc1123(void) {

    char date[HTTTP_MAX_VALUE];


    TEST_ASSERT_EQUAL_INT(HTTTP_ERR_NONE, htttp_format_date(date, sizeof(date)));

    // "Sun, 06 Nov 1994 08:49:37 GMT" is 29 characters
    TEST_ASSERT_EQUAL_UINT(29, strlen(date));
    TEST_ASSERT_EQUAL_STRING(" GMT", date + 25);
    TEST_ASSERT_EQUAL_CHAR(',', date[3]);

}


/* ===== RUNNER ===== */

int main(void) {

    UNITY_BEGIN();

    RUN_TEST(test_parse_minimal_request);
    RUN_TEST(test_parse_request_with_headers_and_body);
    RUN_TEST(test_header_lookup_is_case_insensitive);
    RUN_TEST(test_value_whitespace_is_stripped);

    RUN_TEST(test_reject_unknown_method);
    RUN_TEST(test_reject_wrong_version);
    RUN_TEST(test_reject_missing_request_line_parts);
    RUN_TEST(test_reject_unterminated_headers);
    RUN_TEST(test_reject_header_without_colon);
    RUN_TEST(test_reject_body_without_content_length);
    RUN_TEST(test_reject_content_length_mismatch);
    RUN_TEST(test_reject_non_numeric_content_length);
    RUN_TEST(test_oversize_body_maps_to_413);
    RUN_TEST(test_oversize_frame_maps_to_413);
    RUN_TEST(test_reject_overlong_path);
    RUN_TEST(test_reject_too_many_headers);

    RUN_TEST(test_request_round_trip);
    RUN_TEST(test_response_round_trip_and_auto_date);
    RUN_TEST(test_serialiser_recomputes_content_length);
    RUN_TEST(test_serialise_refuses_small_buffer);
    RUN_TEST(test_set_header_replaces_existing);

    RUN_TEST(test_parse_room_path);
    RUN_TEST(test_reject_bad_room_paths);
    RUN_TEST(test_parse_player_path);

    RUN_TEST(test_snapshot_round_trip);
    RUN_TEST(test_snapshot_encoding_is_big_endian);
    RUN_TEST(test_snapshot_rejects_short_buffer);

    RUN_TEST(test_every_input_round_trips_through_commands);
    RUN_TEST(test_reject_bad_command_bodies);
    RUN_TEST(test_input_none_has_no_wire_form);

    RUN_TEST(test_reason_phrases);
    RUN_TEST(test_error_to_status_mapping);
    RUN_TEST(test_date_is_rfc1123);

    return UNITY_END();

}
