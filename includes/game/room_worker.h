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

typedef struct {
    uint32_t room_id;
    pid_t worker_pid;
    int worker_sock;
} room_slot_t;

int spawn_room_worker(uint32_t room_id, room_slot_t *room);

#endif