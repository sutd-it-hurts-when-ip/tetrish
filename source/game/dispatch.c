#include "dispatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


/*
 * Request dispatch.
 *
 * Deliberately free of sockets and encryption: it takes a parsed request plus the identity the
 * server assigned to this connection, and produces a response. That keeps the authorisation rules
 * in one place and makes them testable without a network.
 *
 * The server is authoritative. A request is only an intent; the game state changes here, never on
 * the client.
 */


/* ===== HELPER PROTOTYPES ===== */

static int authorise(const htttp_request_t *req, uint32_t room_id, uint32_t player_id,
    int expects_player_path);
static int path_targets_room(const char *path, uint32_t room_id);


/* ===== HELPERS ===== */

/**
 * Check that a request is allowed to act on this room and player.
 *
 * The Player-Id header is supplied by the client and therefore untrusted. It is checked against
 * the identity the server bound to this session at JOIN, so a client cannot drive another player's
 * board by editing a header.
 *
 * Returns 0 when authorised, else the status code to answer with.
 */
static int authorise(const htttp_request_t *req, uint32_t room_id, uint32_t player_id,
    int expects_player_path) {

    char *end;
    const char *header;
    long claimed;
    uint32_t path_player = 0;
    uint32_t path_room = 0;


    header = htttp_get_header(req->headers, req->header_count, "Player-Id");

    // every authenticated request must say who it claims to be
    if (header == NULL) {

        return HTTTP_UNAUTHORIZED;

    }

    claimed = strtol(header, &end, 10);

    if (end == header || *end != '\0' || claimed < 0) {

        return HTTTP_BAD_REQUEST;

    }

    // the identity must match the one issued to this session
    if ((uint32_t) claimed != player_id) {

        return HTTTP_FORBIDDEN;

    }

    if (expects_player_path) {

        if (htttp_parse_player_path(req->path, &path_room, &path_player) != HTTTP_ERR_NONE) {

            return HTTTP_NOT_FOUND;

        }

        // the path must also address this player, not merely carry a matching header
        if (path_player != player_id) {

            return HTTTP_FORBIDDEN;

        }

        if (path_room != room_id) {

            return HTTTP_NOT_FOUND;

        }

        return 0;

    }

    if (!path_targets_room(req->path, room_id)) {

        return HTTTP_NOT_FOUND;

    }


    return 0;

}


/**
 * Check that a /room/<id> path addresses this worker's room.
 *
 * Returns 1 when it matches, else 0.
 */
static int path_targets_room(const char *path, uint32_t room_id) {

    uint32_t parsed = 0;


    if (htttp_parse_room_path(path, &parsed) != HTTTP_ERR_NONE) {

        return 0;

    }


    return parsed == room_id;

}


/* ===== FUNCTIONS ===== */

/**
 * Apply a client request to the authoritative game state and build the response.
 *
 * Returns DISPATCH_CLOSE when the connection should be torn down after replying, else
 * DISPATCH_CONTINUE.
 */
dispatch_action_t dispatch_request(const htttp_request_t *req, uint32_t room_id,
    uint32_t player_id, tb_game_t *game, htttp_response_t *res) {

    int denied;
    tb_input_t input = TB_INPUT_NONE;


    if (req == NULL || game == NULL || res == NULL) {

        htttp_response_init(res, HTTTP_INTERNAL_ERROR);

        return DISPATCH_CLOSE;

    }

    switch (req->method) {

        /* ===== GAMEPLAY ===== */

        case HTTTP_METHOD_MOVE:
        case HTTTP_METHOD_ROTATE:
        case HTTTP_METHOD_DROP:
        case HTTTP_METHOD_HOLD:

            denied = authorise(req, room_id, player_id, 1);
            if (denied != 0) {

                htttp_response_init(res, denied);

                return DISPATCH_CONTINUE;

            }

            // a finished game accepts no further input
            if (game->game_over) {

                htttp_response_init(res, HTTTP_CONFLICT);

                return DISPATCH_CONTINUE;

            }

            if (htttp_command_to_input(req->method, req->body, req->body_len, &input)
                != HTTTP_ERR_NONE) {

                htttp_response_init(res, HTTTP_BAD_REQUEST);

                return DISPATCH_CONTINUE;

            }

            tb_apply_input(game, input);

            htttp_response_init(res, HTTTP_OK);

            return DISPATCH_CONTINUE;


        /* ===== SESSION CONTROL ===== */

        case HTTTP_METHOD_START:

            denied = authorise(req, room_id, player_id, 0);
            if (denied != 0) {

                htttp_response_init(res, denied);

                return DISPATCH_CONTINUE;

            }

            // the room ticks from the moment the worker starts, so START only confirms readiness
            htttp_response_init(res, HTTTP_OK);

            return DISPATCH_CONTINUE;


        case HTTTP_METHOD_LEAVE:

            denied = authorise(req, room_id, player_id, 0);
            if (denied != 0) {

                htttp_response_init(res, denied);

                return DISPATCH_CONTINUE;

            }

            htttp_response_init(res, HTTTP_OK);

            return DISPATCH_CLOSE;


        /* ===== NOT VALID FROM A CLIENT ===== */

        case HTTTP_METHOD_JOIN:

            // the session already joined a room, joining twice is a conflict
            htttp_response_init(res, HTTTP_CONFLICT);

            return DISPATCH_CONTINUE;


        case HTTTP_METHOD_STATE:

            // STATE is server originated, a client sending one is speaking out of turn
            htttp_response_init(res, HTTTP_BAD_REQUEST);

            return DISPATCH_CONTINUE;


        default:

            htttp_response_init(res, HTTTP_BAD_REQUEST);

            return DISPATCH_CONTINUE;

    }

}
