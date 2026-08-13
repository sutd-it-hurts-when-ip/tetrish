#include "common/garbage.h"
#include "room_worker.h"
#include "tetrisbrain.h"


#define PFD_MASTER 0
#define PFD_SIGNAL 1
#define PFD_TIMER 2
#define PFD_GARBAGE 3
#define PFDS_COUNT 4

#define TICK_INTERVAL_MS 500 // TODO: placeholder for libtetrisbrain?


/* ===== HELPER PROTOTYPES ===== */

static int create_signalfd(void);
static int create_timerfd(void);
static void handle_garbage(int inbox, uint32_t room_id, tb_game_t *game);
static void handle_master(int sock, uint32_t room_id);
static int handle_signal(int sigfd, uint32_t room_id);
static int handle_timer(int tfd, uint32_t room_id, tb_game_t *game);
static void room_worker_main(uint32_t room_id, int sock);


/* ===== HELPERS ===== */

/**
 * Convert signals to signal file descriptor to be polled and handled in event loop. Handles 
 * SIGINT and SIGTERM.
 * 
 * Returns signal file descriptor on success, else -1.
 */
static int create_signalfd(void) {

    sigset_t mask;


    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigprocmask(SIG_BLOCK, &mask, NULL);


    return signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);

}


/**
 * Create timer file descriptor set to TICK_INTERVAL_MS to be polled and handled in event loop.
 *
 * Returns timer file descriptor on success, else -1.
 */
static int create_timerfd(void) {

    int fd;
    struct itimerspec its;


    // create timer file descriptor
    fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd == -1) {

        return -1;

    }

    // set timer interval
    memset(&its, 0, sizeof(its));
    its.it_interval.tv_nsec = TICK_INTERVAL_MS * 1000000L;
    its.it_value.tv_nsec = TICK_INTERVAL_MS * 1000000L;
    if (timerfd_settime(fd, 0, &its, NULL) == -1) {

        close(fd);
        return -1;

    }


    return fd;

}


/**
 * Process and handle garbage events from room garbage inbox.
 */
static void handle_garbage(int inbox, uint32_t room_id, tb_game_t *game) {

    garbage_event_t garbage;
    char msg[LOG_RECORD_MAXMSG];


    // receive garbage event
    if (receive_garbage(inbox, &garbage) == -1) {

        return;

    }

    snprintf(msg, sizeof(msg), 
        "tetrisd: room %u received %u garbage line(s) from room %u", room_id, garbage.lines, 
        garbage.from_room_id);
    emit_log(LOG_INFO, msg);

    // apply garbage lines to game state
    tb_apply_garbage(game, (int) garbage.lines);

}


/**
 * Process and handle events from master socketpair.
 */
static void handle_master(int sock, uint32_t room_id) {

    int fd;
    char msg[LOG_RECORD_MAXMSG];
    char payload[64];


    // master has given dobby a sock, dobby is free!
    if (receive_fd(sock, &fd, payload, sizeof(payload)) == -1) {

        return;

    }

    snprintf(msg, sizeof(msg), 
        "tetrisd: room %u worker received fd %d, payload '%s'", room_id, fd, payload);
    emit_log(LOG_INFO, msg);

    // TODO: hand off to client-handling logic


    close(fd);

    return;

}


/**
 * Process and handle signals from signal file descriptor.
 *
 * Returns 0 if room worker should stop, else 1.
 */
static int handle_signal(int sigfd, uint32_t room_id) {

    char msg[LOG_RECORD_MAXMSG];
    ssize_t n;
    struct signalfd_siginfo si;


    // loop through pending signals
    while ((n = read(sigfd, &si, sizeof(si))) == (ssize_t) sizeof(si)) {

        // handle by signal number
        switch (si.ssi_signo) {

            case SIGINT:

            case SIGTERM:

            default:

                snprintf(msg, sizeof(msg), 
                    "tetrisd: room %u worker killed by signal %u", room_id, si.ssi_signo);
                emit_log(LOG_INFO, msg);

                return 0;

        }

    }

    
    return 1;

}


/**
 * Process and handle timer expirations from timer file descriptor.
 */
static int handle_timer(int tfd, uint32_t room_id, tb_game_t *game) {

    uint64_t expirations;
    char msg[LOG_RECORD_MAXMSG];
    ssize_t n;


    // read timer expirations
    n = read(tfd, &expirations, sizeof(expirations));
    if (n == -1) {

        snprintf(msg, sizeof(msg), 
            "tetrisd: room %u worker failed to read timer expirations", room_id);
        emit_log(LOG_ERROR, msg);

        return 1;

    }

    // advance game state once per missed tick
    for (uint64_t i = 0; i < expirations; i++) {

        tb_tick(game);

    }

    // stop room worker on game end
    if (game->game_over) {

        snprintf(msg, sizeof(msg), "tetrisd: room %u game over", room_id);
        emit_log(LOG_INFO, msg);

        return 0;

    }


    return 1;

}

/**
 * Main function for child room worker process. Never returns.
 */
static void room_worker_main(uint32_t room_id, int sock) {

    tb_game_t game;
    int garbage_inbox = -1;
    char msg[LOG_RECORD_MAXMSG];
    int n;
    struct pollfd pfds[PFDS_COUNT];
    int sigfd = -1;
    int stay_alive = 1;
    int tfd = -1;


    snprintf(msg, sizeof(msg), 
        "tetrisd: room %u worker start-up successful (pid %d)", room_id, getpid());
    emit_log(LOG_INFO, msg);

    // seed RNG for garbage routing using current timestamp and unique pid
    srand((unsigned) time(NULL) ^ (unsigned) getpid());

    // initialise game
    tb_game_init(&game, (unsigned) time(NULL) ^ (unsigned) getpid());


    /* ===== EVENT SOURCES ===== */

    // create signal file descriptor
    sigfd = create_signalfd();
    if (sigfd == -1) {

        snprintf(msg, sizeof(msg), 
            "tetrisd: room %u worker failed to create signalfd", room_id);
        emit_log(LOG_ERROR, msg);
        _exit(1);

    }

    // create timer file descriptor
    tfd = create_timerfd();
    if (tfd == -1) {

        snprintf(msg, sizeof(msg), 
            "tetrisd: room %u worker failed to create timerfd", room_id);
        emit_log(LOG_ERROR, msg);
        _exit(1);

    }

    // open room garbage inbox
    garbage_inbox = open_garbage_inbox(room_id);
    if (garbage_inbox == -1) {

        snprintf(msg, sizeof(msg), 
            "tetrisd: room %u worker failed to open garbage inbox", room_id);
        emit_log(LOG_ERROR, msg);
        _exit(1);

    }

    // add event sources to poll file descriptors
    memset(pfds, 0, sizeof(pfds));
    pfds[PFD_MASTER].fd = sock;
    pfds[PFD_MASTER].events = POLLIN;
    pfds[PFD_SIGNAL].fd = sigfd;
    pfds[PFD_SIGNAL].events = POLLIN;
    pfds[PFD_TIMER].fd = tfd;
    pfds[PFD_TIMER].events = POLLIN;
    pfds[PFD_GARBAGE].fd = garbage_inbox;
    pfds[PFD_GARBAGE].events = POLLIN;


    /* ===== EVENT LOOP ===== */

    // loop until terminated by signal
    while (stay_alive) {

        /* ===== POLLING ===== */

        // kernel puts daemon to sleep until event from file descriptors
        n = poll(pfds, PFDS_COUNT, -1);
        if (n == -1) {

            // retry if interrupted by signal
            if (errno == EINTR) {

                continue;

            }

            snprintf(msg, sizeof(msg), 
                "tetrisd: room %u worker poll failed", room_id);
            emit_log(LOG_ERROR, msg);

            stay_alive = 0;
            continue;

        }

        
        /* ===== MASTER HANDLER ===== */

        // poll() reported master socketpair event
        if (pfds[PFD_MASTER].revents & POLLIN) {

            // delegate to helper function to handle master
            handle_master(sock, room_id);

        }

    
        /* ===== SIGNAL HANDLER ===== */

        // poll() reported signal event
        if (pfds[PFD_SIGNAL].revents & POLLIN) {

            // delegate to helper function to handle signal
            stay_alive = handle_signal(sigfd, room_id);

        }


        /* ===== TIMER HANDLER ===== */

        // poll() reported timer event
        if (pfds[PFD_TIMER].revents & POLLIN) {

            // delegate to helper function to handle timer
            stay_alive = handle_timer(tfd, room_id, &game);

        }


        /* ===== GARBAGE HANDLER ===== */

        // poll() reported garbage event
        if (pfds[PFD_GARBAGE].revents & POLLIN) {

            // delegate to helper function to handle garbage
            handle_garbage(garbage_inbox, room_id, &game);

        }

    }


    snprintf(msg, sizeof(msg), "tetrisd: room %u worker shutting down", room_id);
    emit_log(LOG_INFO, msg);

    close_garbage_inbox(garbage_inbox, room_id);
    close(tfd);
    close(sigfd);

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