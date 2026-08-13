#ifndef GARBAGE_H
#define GARBAGE_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mqueue.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>

#include "common/lobby.h"

#define GARBAGE_MQ_MAXMSG 10

typedef struct {
    uint32_t from_room_id;
    uint32_t lines;
} garbage_event_t;

int close_garbage_inbox(mqd_t inbox, uint32_t room_id);
mqd_t open_garbage_inbox(uint32_t room_id);
uint32_t pick_other_room(lobby_t *lobby, uint32_t self_room_id);
int receive_garbage(mqd_t inbox, garbage_event_t *garbage);
int send_garbage(uint32_t from_room_id, uint32_t to_room_id, uint32_t lines);

#endif