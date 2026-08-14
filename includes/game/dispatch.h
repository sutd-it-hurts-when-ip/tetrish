#ifndef DISPATCH_H
#define DISPATCH_H

#include <stdint.h>

#include "libhtttp/htttp.h"
#include "libtetrisbrain/tetrisbrain.h"

/* ===== ACTIONS ===== */

typedef enum {
    // keep serving this client
    DISPATCH_CONTINUE = 0,

    // answer, then close the connection
    DISPATCH_CLOSE
} dispatch_action_t;


/* ===== DISPATCH ===== */

dispatch_action_t dispatch_request(const htttp_request_t *req, uint32_t room_id,
    uint32_t player_id, tb_game_t *game, htttp_response_t *res);

#endif
