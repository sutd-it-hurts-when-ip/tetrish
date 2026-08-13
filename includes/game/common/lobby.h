#ifndef LOBBY_H
#define LOBBY_H

#include <fcntl.h>
#include <stdatomic.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

#include "common/room_worker.h"

typedef struct {
    _Atomic uint32_t room_id;
    _Atomic pid_t worker_pid;
} lobby_room_t;

typedef struct {
    _Atomic uint32_t room_count;
    lobby_room_t rooms[MAX_ROOMS];
} lobby_t;

lobby_t *create_lobby(void);
void destroy_lobby(lobby_t *lobby);
lobby_t *get_lobby(void);

#endif