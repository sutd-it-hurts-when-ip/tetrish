#ifndef ROOM_WORKER_H
#define ROOM_WORKER_H

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "common/fd_pass.h"
#include "common/log_producer.h"
#include "common/log_record.h"

#define MAX_ROOMS 64

typedef struct {
    uint32_t room_id;
    pid_t worker_pid;
    int worker_sock;
} room_slot_t;

int spawn_room_worker(uint32_t room_id, room_slot_t *room);

#endif