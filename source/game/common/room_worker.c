#include "common/room_worker.h"


/* ===== HELPER PROTOTYPES ===== */

static void room_worker_main(uint32_t room_id, int sock);


/* ===== HELPERS ===== */

/**
 * Main function for child room worker process. Never returns.
 */
static void room_worker_main(uint32_t room_id, int sock) {

    int fd;
    char msg[LOG_RECORD_MAXMSG];
    char payload[64];


    snprintf(msg, sizeof(msg), 
        "tetrisd: room %u worker start-up successful (pid %d)", room_id, getpid());
    emit_log(LOG_INFO, msg);

    while (1) {

        // master has given dobby a sock, dobby is free!
        if (receive_fd(sock, &fd, payload, sizeof(payload)) == -1) {

            // master died
            break;

        }

        snprintf(msg, sizeof(msg), 
            "tetrisd: room %u worker received fd %d, payload '%s'", room_id, fd, payload);
        emit_log(LOG_INFO, msg);


        close(fd);

    }


    snprintf(msg, sizeof(msg), "tetrisd: room %u worker shutting down", room_id);
    emit_log(LOG_INFO, msg);

    _exit(0);

}


/* ===== FUNCTIONS ===== */

/**
 * Fork off child room worker process for room_id connected to master process via socketpair. Only
 * master process returns.
 * 
 * Returns 0 on success, else -1.
 */
int spawn_room_worker(uint32_t room_id, room_slot_t *room) {

    pid_t pid;
    int sv[2];


    // creates pair of connected two-way sockets for UNIX local communication
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) == -1) {

        return -1;

    }


    /* ===== FORK OFF ===== */

    // fork off child process and get process id of process running
    pid = fork();

    // fork error handler
    if (pid < 0) {
        
        close(sv[0]);
        close(sv[1]);
        return -1;

    }


    /* ===== CHILD PROCESS ===== */

    if (pid == 0) {

        // keep only second end of socketpair
        close(sv[0]);

        // reset drops accounting
        reset_log_producer();

        // send child to work
        room_worker_main(room_id, sv[1]);

    }


    /* ===== PARENT PROCESS ===== */

    // keep only first end of socketpair
    close(sv[1]);

    // update room slot
    room->room_id = room_id;
    room->worker_pid = pid;
    room->worker_sock = sv[0];


    return 0;

}