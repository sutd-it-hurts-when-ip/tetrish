#include "common/garbage.h"
#include "dispatch.h"
#include "room_worker.h"
#include "tetrisbrain.h"


#define PFD_MASTER 0
#define PFD_SIGNAL 1
#define PFD_TIMER 2
#define PFD_GARBAGE 3
#define PFD_CLIENT 4
#define PFDS_COUNT 5

// tb_tick is a frame tick, not a gravity tick: libtetrisbrain counts gravity_period (30) and
// lock_delay_max (10) in whole ticks, and tetrisu drives it at roughly 60fps. Ticking the server
// any slower stretches those counters by the same factor, so 500ms here meant one row of gravity
// every 15 seconds. Matching tetrisu's frame rate keeps the game running at its intended speed.
#define TICK_INTERVAL_MS 16

// pushing a snapshot on every frame would be 60 per second per client for no visible gain, so
// state goes out at roughly 30Hz while the game itself still advances every frame
#define STATE_INTERVAL_TICKS 2

// clearing this many lines at once starts sending garbage to another room
#define GARBAGE_MIN_LINES 2

// request allowance, refilled once per window. one window is about a second of ticks, and a human
// cannot press keys anywhere near this fast, so only a flooding client is ever throttled
#define RATE_LIMIT_WINDOW_TICKS 60
#define RATE_LIMIT_PER_WINDOW 120


/* ===== TYPES ===== */

/*
 * Everything the worker knows about its one player.
 *
 * A room holds a single player, so this is a plain struct rather than a table.
 */
typedef struct {
    int connected;
    uint32_t player_id;
    sh_session_t session;

    // requests seen in the current rate limit window
    int requests_this_window;

    // cumulative line count at the previous tick, used to spot a fresh multi-line clear
    uint32_t last_lines_cleared;
} client_t;


/* ===== HELPER PROTOTYPES ===== */

static int create_signalfd(void);
static int create_timerfd(void);
static void disconnect_client(client_t *client, uint32_t room_id, const char *why);
static void handle_client(client_t *client, uint32_t room_id, tb_game_t *game);
static void handle_garbage(int inbox, uint32_t room_id, tb_game_t *game);
static void handle_master(int sock, uint32_t room_id, client_t *client);
static int handle_signal(int sigfd, uint32_t room_id);
static int handle_timer(int tfd, uint32_t room_id, tb_game_t *game);
static void push_state(client_t *client, uint32_t room_id, const tb_game_t *game);
static void room_worker_main(uint32_t room_id, int sock);
static int send_response(client_t *client, const htttp_response_t *res);
static void spread_garbage(client_t *client, uint32_t room_id, const tb_game_t *game);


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
 * Close the client connection and forget its session.
 */
static void disconnect_client(client_t *client, uint32_t room_id, const char *why) {

    char msg[LOG_RECORD_MAXMSG];


    if (client == NULL || !client->connected) {

        return;

    }

    snprintf(msg, sizeof(msg), "tetrisd: room %u player %u disconnected (%s)", room_id,
        client->player_id, why);
    emit_log(LOG_INFO, msg);

    // wipes the session key as well as closing the socket
    sh_close(&client->session);

    memset(client, 0, sizeof(*client));

}


/**
 * Process and handle requests arriving from the connected client.
 *
 * Several requests may be waiting, so the session is drained until it reports nothing more.
 */
static void handle_client(client_t *client, uint32_t room_id, tb_game_t *game) {

    if (client == NULL || !client->connected) {

        return;

    }

    for (;;) {

        dispatch_action_t action;
        unsigned char plain[SH_MAX_PLAIN];
        size_t plain_len = 0;
        htttp_request_t req;
        htttp_response_t res;
        int result;


        result = sh_recv(&client->session, plain, sizeof(plain), &plain_len);

        // nothing further buffered, wait for the next poll
        if (result == SH_AGAIN) {

            return;

        }

        if (result == SH_CLOSED) {

            disconnect_client(client, room_id, "peer closed");

            return;

        }

        // a failed tag means the record was forged or corrupted, the session is no longer trusted
        if (result != SH_OK) {

            disconnect_client(client, room_id, sh_strerror(result));

            return;

        }

        // throttle a client that floods faster than the game can meaningfully consume
        if (++client->requests_this_window > RATE_LIMIT_PER_WINDOW) {

            htttp_response_init(&res, HTTTP_TOO_MANY_REQUESTS);

            if (send_response(client, &res) == -1) {

                disconnect_client(client, room_id, "write failed");

            }

            continue;

        }

        result = htttp_parse_request(plain, plain_len, &req);
        if (result != HTTTP_ERR_NONE) {

            htttp_response_init(&res, htttp_error_to_status(result));

            if (send_response(client, &res) == -1) {

                disconnect_client(client, room_id, "write failed");

            }

            continue;

        }

        action = dispatch_request(&req, room_id, client->player_id, game, &res);

        if (send_response(client, &res) == -1) {

            disconnect_client(client, room_id, "write failed");

            return;

        }

        if (action == DISPATCH_CLOSE) {

            disconnect_client(client, room_id, "client left");

            return;

        }

    }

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
 *
 * The master hands over a client socket together with the session key it negotiated, since only
 * the master ran the handshake and the worker cannot decrypt anything without it.
 */
static void handle_master(int sock, uint32_t room_id, client_t *client) {

    int fd = -1;
    client_handoff_t handoff;
    char msg[LOG_RECORD_MAXMSG];
    int n;
    htttp_response_t res;


    // master has given dobby a sock, dobby is free!
    n = receive_fd(sock, &fd, &handoff, sizeof(handoff));
    if (n == -1) {

        return;

    }

    // a short payload cannot be a handoff, do not read fields that never arrived
    if ((size_t) n != sizeof(handoff)) {

        snprintf(msg, sizeof(msg),
            "tetrisd: room %u worker got a %d byte handoff, expected %zu", room_id, n,
            sizeof(handoff));
        emit_log(LOG_ERROR, msg);

        if (fd >= 0) {

            close(fd);

        }

        return;

    }

    // one player per room, so a second handoff should never happen
    if (client->connected) {

        emit_log(LOG_WARN, "tetrisd: room worker already has a client, refusing handoff");
        close(fd);

        return;

    }

    memset(client, 0, sizeof(*client));
    client->connected = 1;
    client->player_id = handoff.player_id;

    sh_session_init(&client->session, fd, handoff.key);

    // the key now lives in the session, clear the copy that arrived over the socket
    OPENSSL_cleanse(&handoff, sizeof(handoff));

    snprintf(msg, sizeof(msg), "tetrisd: room %u accepted player %u on fd %d", room_id,
        client->player_id, fd);
    emit_log(LOG_INFO, msg);

    // confirm the join, this is the client's signal that the room is live
    htttp_response_init(&res, HTTTP_CREATED);

    ; // empty statement to ignore statement warning
    char player_id[16];

    snprintf(player_id, sizeof(player_id), "%u", client->player_id);
    htttp_set_header(res.headers, &res.header_count, "Player-Id", player_id);

    if (send_response(client, &res) == -1) {

        disconnect_client(client, room_id, "failed to confirm join");

    }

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
 * Push the authoritative game state to the client.
 *
 * The server owns the board, so the client is told what the state is rather than asked to compute
 * it. A failure here disconnects, since a client that cannot be updated has nothing to render.
 */
static void push_state(client_t *client, uint32_t room_id, const tb_game_t *game) {

    unsigned char encoded[HTTTP_SNAPSHOT_LEN];
    size_t encoded_len = 0;
    char path[HTTTP_MAX_PATH];
    htttp_request_t state;
    tb_snapshot_t snap;


    if (client == NULL || !client->connected) {

        return;

    }

    tb_snapshot(game, &snap);

    if (htttp_encode_snapshot(&snap, encoded, sizeof(encoded), &encoded_len) != HTTTP_ERR_NONE) {

        return;

    }

    // STATE is a server originated message, so it is shaped as a request rather than a response
    snprintf(path, sizeof(path), "/room/%u", room_id);
    htttp_request_init(&state, HTTTP_METHOD_STATE, path);

    htttp_set_header(state.headers, &state.header_count, "Content-Type",
        "application/tetris-state");

    if (htttp_set_body(state.body, &state.body_len, encoded, encoded_len) != HTTTP_ERR_NONE) {

        return;

    }

    ; // empty statement to ignore statement warning
    unsigned char out[SH_MAX_PLAIN];
    size_t out_len = 0;


    if (htttp_serialise_request(&state, out, sizeof(out), &out_len) != HTTTP_ERR_NONE) {

        return;

    }

    if (sh_send(&client->session, out, out_len) != SH_OK) {

        disconnect_client(client, room_id, "state push failed");

    }

}


/**
 * Serialise and send a response over the client session.
 *
 * Returns 0 on success, else -1.
 */
static int send_response(client_t *client, const htttp_response_t *res) {

    unsigned char out[SH_MAX_PLAIN];
    size_t out_len = 0;


    if (client == NULL || !client->connected || res == NULL) {

        return -1;

    }

    if (htttp_serialise_response(res, out, sizeof(out), &out_len) != HTTTP_ERR_NONE) {

        return -1;

    }


    return sh_send(&client->session, out, out_len) == SH_OK ? 0 : -1;

}


/**
 * Convert a fresh multi-line clear into garbage for another room.
 *
 * Clearing N lines at once sends N-1 rows to a random other room, which is what makes the game a
 * battle royale rather than several independent games. Routing happens server side over the
 * existing message queues, so a client can never choose or forge a target.
 */
static void spread_garbage(client_t *client, uint32_t room_id, const tb_game_t *game) {

    uint32_t cleared;
    lobby_t *lobby;
    char msg[LOG_RECORD_MAXMSG];
    uint32_t target;


    if (client == NULL) {

        return;

    }

    // lines_cleared is cumulative, so the delta is what happened since the last tick
    if (game->lines_cleared <= client->last_lines_cleared) {

        return;

    }

    cleared = game->lines_cleared - client->last_lines_cleared;
    client->last_lines_cleared = game->lines_cleared;

    // a single line is absorbed, only a multi-line clear attacks
    if (cleared < GARBAGE_MIN_LINES) {

        return;

    }

    lobby = get_lobby();
    if (lobby == NULL) {

        return;

    }

    target = pick_other_room(lobby, room_id);

    // nobody else is playing, so the attack has nowhere to land
    if (target == 0) {

        return;

    }

    if (send_garbage(room_id, target, cleared - 1) == -1) {

        snprintf(msg, sizeof(msg), "tetrisd: room %u failed to send garbage to room %u", room_id,
            target);
        emit_log(LOG_WARN, msg);

        return;

    }

    snprintf(msg, sizeof(msg), "tetrisd: room %u cleared %u lines, sent %u garbage to room %u",
        room_id, cleared, cleared - 1, target);
    emit_log(LOG_INFO, msg);

}


/**
 * Main function for child room worker process. Never returns.
 */
static void room_worker_main(uint32_t room_id, int sock) {

    client_t client;
    tb_game_t game;
    int garbage_inbox = -1;

    // set once a player has been handed over, so leaving can be told apart from not arriving yet
    int had_client = 0;

    // tick the last snapshot went out on, so state pushes can run slower than the game
    uint64_t last_state_tick = 0;

    char msg[LOG_RECORD_MAXMSG];
    int n;
    struct pollfd pfds[PFDS_COUNT];
    int sigfd = -1;
    int stay_alive = 1;
    int tfd = -1;

    // tick the current rate limit window opened on
    uint64_t window_start_tick = 0;


    memset(&client, 0, sizeof(client));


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
    pfds[PFD_CLIENT].events = POLLIN;


    /* ===== EVENT LOOP ===== */

    // loop until terminated by signal
    while (stay_alive) {

        /* ===== POLLING ===== */

        // the client slot is only armed once a player has actually been handed over, poll ignores
        // a negative descriptor
        pfds[PFD_CLIENT].fd = client.connected ? client.session.fd : -1;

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
            handle_master(sock, room_id, &client);

            if (client.connected) {

                had_client = 1;

            }

        }

    
        /* ===== SIGNAL HANDLER ===== */

        // poll() reported signal event
        if (pfds[PFD_SIGNAL].revents & POLLIN) {

            // delegate to helper function to handle signal
            stay_alive = handle_signal(sigfd, room_id);

        }


        /* ===== CLIENT HANDLER ===== */

        // a hung-up client will never send again, drop it without trying to read
        if (client.connected && (pfds[PFD_CLIENT].revents & (POLLHUP | POLLERR))) {

            disconnect_client(&client, room_id, "peer hung up");

        } else if (client.connected && (pfds[PFD_CLIENT].revents & POLLIN)) {

            // delegate to helper function to handle client requests
            handle_client(&client, room_id, &game);

        }


        /* ===== TIMER HANDLER ===== */

        // poll() reported timer event
        if (pfds[PFD_TIMER].revents & POLLIN) {

            // delegate to helper function to handle timer
            stay_alive = handle_timer(tfd, room_id, &game);

            // a multi-line clear during those ticks becomes an attack on another room
            spread_garbage(&client, room_id, &game);

            // the client renders whatever the server says the board is, but it does not need a
            // frame every tick
            if (game.tick - last_state_tick >= STATE_INTERVAL_TICKS) {

                push_state(&client, room_id, &game);
                last_state_tick = game.tick;

            }

            // refill the request allowance once per window
            if (game.tick - window_start_tick >= RATE_LIMIT_WINDOW_TICKS) {

                client.requests_this_window = 0;
                window_start_tick = game.tick;

            }

        }


        /* ===== GARBAGE HANDLER ===== */

        // poll() reported garbage event
        if (pfds[PFD_GARBAGE].revents & POLLIN) {

            // delegate to helper function to handle garbage
            handle_garbage(garbage_inbox, room_id, &game);

        }


        /* ===== ROOM LIFETIME ===== */

        // a room exists to serve one player, so it closes when that player goes. exiting lets the
        // master reap it through the existing SIGCHLD path, which frees both the room slot and the
        // lobby entry, and stops garbage being routed to an empty board
        if (had_client && !client.connected) {

            snprintf(msg, sizeof(msg), "tetrisd: room %u closing, player has left", room_id);
            emit_log(LOG_INFO, msg);

            stay_alive = 0;

        }

    }


    snprintf(msg, sizeof(msg), "tetrisd: room %u worker shutting down", room_id);
    emit_log(LOG_INFO, msg);

    disconnect_client(&client, room_id, "room closing");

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