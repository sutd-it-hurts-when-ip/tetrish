#include "tetrisd.h"


#define PFD_SIGNAL 0
#define PFDS_COUNT 1

#define SPAWN_TIMEOUT 5


/* ===== GLOBAL VARIABLES ===== */

static config_t config;
static lobby_t *lobby;
static room_slot_t rooms[MAX_ROOMS];

const char *PID_PATH = "/tmp/tetrisd.pid";
const char *WORK_DIR = "/";

int stay_alive = 1;


/* ===== HELPER PROTOTYPES ===== */

static sigset_t build_signal_block(void);
static int create_room(uint32_t room_id);
static int create_signalfd(void);
static room_slot_t *get_empty_room(void);
static room_slot_t *get_room_by_pid(pid_t pid);
static void handle_signal(int sigfd);


/* ===== HELPERS ===== */

/**
 * Build signal mask and block signals. Handles SIGCHLD, SIGHUP, SIGINT, SIGTERM, and SIGUSR1.
 * 
 * Returns signal mask.
 */
static sigset_t build_signal_block(void) {

    sigset_t mask;


    // initialise empty signal set
    sigemptyset(&mask);

    // block SIGCHLD, SIGHUP, SIGINT, SIGTERM, and SIGUSR1
    sigaddset(&mask, SIGCHLD);
    sigaddset(&mask, SIGHUP);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGUSR1);
    sigprocmask(SIG_BLOCK, &mask, NULL);


    return mask;

}


/**
 * Create new room by claiming empty room slot and spawning room worker.
 * 
 * Returns 0 on success, else -1.
 */
static int create_room(uint32_t room_id) {

    size_t index;
    char msg[LOG_RECORD_MAXMSG];
    room_slot_t *room;


    // get empty room to use
    room = get_empty_room();
    if (room == NULL) {

        snprintf(msg, sizeof(msg), 
            "tetrisd: room table full, cannot create room %u", room_id);
        emit_log(LOG_ERROR, msg);
        return -1;

    }

    // spawn and run child room worker process
    if (spawn_room_worker(room_id, room) == -1) {

        snprintf(msg, sizeof(msg), 
            "tetrisd: failed to spawn room %u worker", room_id);
        emit_log(LOG_ERROR, msg);
        return -1;

    }

    // master process mirrors room into shared lobby
    index = (size_t) (room - rooms);
    lobby->rooms[index].room_id = room_id;
    lobby->rooms[index].worker_pid = room->worker_pid;
    lobby->room_count++;


    return 0;

}


/**
 * Convert signals to signal file descriptor to be polled and handled in event loop. Handles 
 * SIGHUP, SIGINT, SIGTERM, and SIGUSR1.
 * 
 * Returns signal file descriptor on success, else -1.
 */
static int create_signalfd(void) {

    sigset_t mask;


    mask = build_signal_block();

    return signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);

}


/**
 * Get first empty room slot found.
 * 
 * Returns room slot if found, else NULL.
 */
static room_slot_t *get_empty_room(void) {

    // scan through all room slots
    for (int i = 0; i < MAX_ROOMS; i++) {

        // empty room slot found
        if (rooms[i].worker_pid == 0) {

            return &rooms[i];

        }

    }


    return NULL;

}


/**
 * Get room slot belonging to worker pid.
 *
 * Returns room slot if found, else NULL.
 */
static room_slot_t *get_room_by_pid(pid_t pid) {

    // scan through all room slots
    for (int i = 0; i < MAX_ROOMS; i++) {

        // pid match found
        if (rooms[i].worker_pid == pid) {

            return &rooms[i];

        }

    }


    return NULL;

}


/**
 * Process and handle signals from signal file descriptor.
 */
static void handle_signal(int sigfd) {

    char msg[LOG_RECORD_MAXMSG];
    ssize_t n;
    struct signalfd_siginfo si;


    // loop through pending signals
    while ((n = read(sigfd, &si, sizeof(si))) == (ssize_t) sizeof(si)) {

        // handle by signal number
        switch (si.ssi_signo) {

            case SIGCHLD:

                ; // empty statement to ignore statement warning
                size_t index;
                pid_t pid;
                room_slot_t *room;
                int wstatus;


                // reap each terminated child process
                while ((pid = waitpid(-1, &wstatus, WNOHANG)) > 0) {

                    // get room slot with matching pid
                    room = get_room_by_pid(pid);
                    if (room == NULL) {

                        snprintf(msg, sizeof(msg), 
                            "tetrisd: reaped untracked child process (pid %d)", pid);
                        emit_log(LOG_WARN, msg);
                        continue;

                    }

                    // handle child process terminated by signal
                    if (WIFSIGNALED(wstatus)) {

                        snprintf(msg, sizeof(msg), 
                            "tetrisd: room %u worker (pid %d) killed by signal %d", 
                            room->room_id, pid, WTERMSIG(wstatus));

                    // handle child process normal exit
                    } else {

                        snprintf(msg, sizeof(msg), 
                            "tetrisd: room %u worker (pid %d) exited normally", 
                            room->room_id, pid);

                    }

                    emit_log(LOG_INFO, msg);

                    // clear room from lobby
                    index = (size_t) (room - rooms);
                    lobby->rooms[index].room_id = 0;
                    lobby->rooms[index].worker_pid = 0;
                    lobby->room_count--;

                    // reset room slot
                    room->room_id = 0;
                    room->worker_pid = 0;
                    close(room->worker_sock);

                }


                break;


            case SIGHUP:

                // TODO: reload config
                load_config(&config);
                emit_log(LOG_INFO, "tetrisd: config reloaded");


                break;


            case SIGUSR1:

                ; // empty statement to ignore statement warning
                int active = 0;
                char entry[LOG_RECORD_MAXMSG];
                int entry_len;
                int header_len;
                int msg_len;
                int page = 1;

                
                // start new logs message
                header_len = snprintf(msg, sizeof(msg), 
                    "tetrisd: state dump (page %d)", page);
                msg_len = header_len;

                // scan through all room slots
                for (int i = 0; i < MAX_ROOMS; i++) {

                    // skip empty rooms
                    if (rooms[i].worker_pid == 0) {

                        continue;

                    }

                    // update active rooms count
                    active++;

                    // prepare room entry
                    entry_len = snprintf(entry, sizeof(entry), 
                        "\nroom %u, pid %d", rooms[i].room_id, rooms[i].worker_pid);

                    // flush current page and start new page if room entry cannot fit
                    if ((size_t) (msg_len + entry_len + 1) >= sizeof(msg)) {

                        emit_log(LOG_INFO, msg);

                        page++;
                        header_len = snprintf(msg, sizeof(msg), 
                            "tetrisd: state dump (page %d)", page);
                        msg_len = header_len;

                    }

                    // add entry to message
                    msg_len += snprintf(msg + msg_len, sizeof(msg) - msg_len, 
                        "%s", entry);

                }

                // flush last page if message contains room entries
                if (msg_len > header_len) {

                    emit_log(LOG_INFO, msg);

                }

                // log active rooms
                snprintf(msg, sizeof(msg), "tetrisd: %d active room(s)", active);
                emit_log(LOG_INFO, msg);


                break;


            case SIGINT:

            case SIGTERM:

            default:

                // terminate event loop
                stay_alive = 0;
                break;

        }

    }

    // handle read error
    if (n == -1 && errno != EAGAIN) {

        emit_log(LOG_ERROR, "tetrisd: failed to read pending signals");

    }

}


/* ===== MAIN FUNCTION ===== */

int main(void) {

    int n;
    struct pollfd pfds[PFDS_COUNT];
    int sigfd;


    /* ===== CONFIG ===== */

    // load config to config global variable
    load_config(&config);


    /* ===== DAEMON SPAWN ===== */

    // block signals to survive setup
    signal(SIGPIPE, SIG_IGN);
    build_signal_block();

    // only daemon survives this point onwards
    if (spawn_daemon("tetrisd", WORK_DIR, PID_PATH, 
        SPAWN_TIMEOUT) == -1) {

        return EXIT_FAILURE;

    }

    // create shared memory lobby
    lobby = create_lobby();
    if (lobby == NULL) {

        send_daemon_status(errno);
        return EXIT_FAILURE;

    }


    /* ===== EVENT SOURCES ===== */

    // create signal file descriptor
    sigfd = create_signalfd();
    if (sigfd == -1) {

        send_daemon_status(errno);
        return EXIT_FAILURE;

    }

    // add event sources to poll file descriptors
    memset(pfds, 0, sizeof(pfds));
    pfds[PFD_SIGNAL].fd = sigfd;
    pfds[PFD_SIGNAL].events = POLLIN;


    /* ===== EVENT LOOP ===== */

    // notify daemon ready status
    // daemon is now fully reliant on logs for error reporting
    send_daemon_status(0);
    emit_log(LOG_INFO, "tetrisd: hello world!");

    // TODO: temporary test spawn
    create_room(67);

    // loop until terminated by signal
    while(stay_alive) {


        /* ===== POLLING ===== */

        // kernel puts daemon to sleep until event from file descriptors
        n = poll(pfds, PFDS_COUNT, -1);
        if (n == -1) {

            // retry if interrupted by signal
            if (errno == EINTR) {

                continue;

            }

            emit_log(LOG_ERROR, "tetrisd: poll failed");

            stay_alive = 0;
            continue;

        }

    
        /* ===== SIGNAL HANDLER ===== */

        // poll() reported signal event
        if (pfds[PFD_SIGNAL].revents & POLLIN) {

            // delegate to helper function to handle signal
            handle_signal(sigfd);

        }

    }


    /* ===== SHUTDOWN ===== */

    emit_log(LOG_INFO, "tetrisd: goodbye cruel world!");

    destroy_lobby(lobby);

    unlink(PID_PATH);

    close(sigfd);


    return EXIT_SUCCESS;

}