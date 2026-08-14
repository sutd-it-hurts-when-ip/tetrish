#ifndef ROOM_WORKER_H
#define ROOM_WORKER_H

#define MAX_ROOMS 64

#include <sched.h>
#include <signal.h>
#include <string.h>
#include <sys/poll.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "common/fd_pass.h"
#include "common/log_producer.h"
#include "common/log_record.h"
#include "libtetrisbrain/tetrisbrain.h"
#include "libtetrissh/tetrissh.h"

typedef struct {
    uint32_t room_id;
    pid_t worker_pid;
    int worker_sock;

    // a room holds one player, so this gates a second joiner with 409 Conflict
    int has_client;
} room_slot_t;

/*
 * Payload the master sends alongside a client socket over SCM_RIGHTS.
 *
 * The master completes the handshake, so it is the only process that knows the session key. The
 * key travels with the descriptor because the room worker has to decrypt everything that arrives
 * on it afterwards. This crosses a socketpair between parent and child, never a network.
 */
typedef struct {
    uint32_t room_id;
    uint32_t player_id;
    unsigned char key[SH_KEY_LEN];
} client_handoff_t;

int spawn_room_worker(uint32_t room_id, room_slot_t *room);

#endif