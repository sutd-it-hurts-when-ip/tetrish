#include "tetrisd.h"


#define PFD_SIGNAL 0
#define PFD_LISTEN 1
#define PFD_FIXED 2

// connections still completing their handshake, bounded so a flood cannot exhaust memory
#define MAX_PENDING 32

#define PFDS_COUNT (PFD_FIXED + MAX_PENDING)

#define LISTEN_BACKLOG 16
#define SPAWN_TIMEOUT 5


/* ===== TYPES ===== */

typedef enum {
    PENDING_FREE = 0,

    // running the secure handshake
    PENDING_HANDSHAKE,

    // handshake done, waiting for the client's opening JOIN
    PENDING_AWAIT_JOIN
} pending_state_t;

/*
 * A client the master is still working on.
 *
 * The master owns a connection only until it knows which room the client wants. Everything here is
 * driven from the poll loop and never blocks, so one slow or hostile client delays only itself and
 * the control plane stays responsive.
 */
typedef struct {
    pending_state_t state;
    int fd;
    sh_handshake_t hs;
    sh_session_t session;
    time_t deadline;
} pending_conn_t;


/* ===== GLOBAL VARIABLES ===== */

static unsigned char cert_pem[SH_MAX_HANDSHAKE_BLOB];
static size_t cert_pem_len;
static config_t config;
static int listen_fd = -1;
static lobby_t *lobby;
static pending_conn_t pending[MAX_PENDING];
static EVP_PKEY *priv_key;
static room_slot_t rooms[MAX_ROOMS];

const char *PID_PATH = "/tmp/tetrisd.pid";
const char *WORK_DIR = "/";

int stay_alive = 1;


/* ===== HELPER PROTOTYPES ===== */

static sigset_t build_signal_block(void);
static int create_room(uint32_t room_id);
static int create_signalfd(void);
static void drop_pending(pending_conn_t *conn, const char *why);
static room_slot_t *get_empty_room(void);
static pending_conn_t *get_free_pending(void);
static room_slot_t *get_room_by_id(uint32_t room_id);
static room_slot_t *get_room_by_pid(pid_t pid);
static void handle_listener(void);
static void handle_pending(pending_conn_t *conn);
static void handle_signal(int sigfd);
static int load_server_identity(void);
static int poll_timeout_ms(void);
static void reap_expired_pending(void);
static int resolve_project_path(const char *relative, char *out, size_t out_size);
static void route_join(pending_conn_t *conn, const htttp_request_t *req);
static void send_status(pending_conn_t *conn, int status);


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
 * Close a pending connection and release its slot.
 */
static void drop_pending(pending_conn_t *conn, const char *why) {

    char msg[LOG_RECORD_MAXMSG];


    if (conn == NULL || conn->state == PENDING_FREE) {

        return;

    }

    snprintf(msg, sizeof(msg), "tetrisd: dropping client on fd %d (%s)", conn->fd, why);
    emit_log(LOG_INFO, msg);

    // sh_close wipes the session key as well as closing the socket
    if (conn->state == PENDING_AWAIT_JOIN) {

        sh_close(&conn->session);

    } else if (conn->fd >= 0) {

        close(conn->fd);

    }

    memset(conn, 0, sizeof(*conn));
    conn->state = PENDING_FREE;
    conn->fd = -1;

}


/**
 * Get first free pending connection slot.
 *
 * Returns the slot if found, else NULL.
 */
static pending_conn_t *get_free_pending(void) {

    for (int i = 0; i < MAX_PENDING; i++) {

        if (pending[i].state == PENDING_FREE) {

            return &pending[i];

        }

    }


    return NULL;

}


/**
 * Get room slot serving room_id.
 *
 * Returns the room slot if found, else NULL.
 */
static room_slot_t *get_room_by_id(uint32_t room_id) {

    // scan through all room slots
    for (int i = 0; i < MAX_ROOMS; i++) {

        // only live rooms count, an empty slot has no worker
        if (rooms[i].worker_pid != 0 && rooms[i].room_id == room_id) {

            return &rooms[i];

        }

    }


    return NULL;

}


/**
 * Accept every connection currently waiting on the listening socket.
 */
static void handle_listener(void) {

    char msg[LOG_RECORD_MAXMSG];
    char peer[64];


    // drain the accept queue, the listener is edge triggered in practice under load
    for (;;) {

        pending_conn_t *conn;
        int fd;


        fd = accept_client(listen_fd);
        if (fd == -1) {

            // no more connections waiting
            if (errno == EAGAIN || errno == EWOULDBLOCK) {

                return;

            }

            emit_log(LOG_ERROR, "tetrisd: accept failed");

            return;

        }

        conn = get_free_pending();

        // refuse rather than queue without bound, this is the backpressure limit
        if (conn == NULL) {

            emit_log(LOG_WARN, "tetrisd: pending connection table full, refusing client");
            close(fd);

            continue;

        }

        describe_peer(fd, peer, sizeof(peer));

        snprintf(msg, sizeof(msg), "tetrisd: accepted client from %s on fd %d", peer, fd);
        emit_log(LOG_INFO, msg);

        memset(conn, 0, sizeof(*conn));
        conn->state = PENDING_HANDSHAKE;
        conn->fd = fd;

        // a client that never finishes the handshake is reaped at this deadline
        conn->deadline = time(NULL) + SH_HANDSHAKE_TIMEOUT_S;

        sh_server_init(&conn->hs, fd);

        // bytes may already be waiting, so try to make progress immediately
        handle_pending(conn);

    }

}


/**
 * Advance a pending connection as far as its available bytes allow.
 */
static void handle_pending(pending_conn_t *conn) {

    if (conn == NULL || conn->state == PENDING_FREE) {

        return;

    }


    /* ===== HANDSHAKE ===== */

    if (conn->state == PENDING_HANDSHAKE) {

        int result;


        result = sh_server_step(&conn->hs, priv_key, cert_pem, cert_pem_len);

        // still waiting on the peer, the poll loop will call back
        if (result == SH_AGAIN) {

            return;

        }

        if (result != SH_OK) {

            drop_pending(conn, sh_strerror(result));

            return;

        }

        // adopt carries over any request the client pipelined behind its key
        sh_server_adopt(&conn->session, &conn->hs);

        conn->state = PENDING_AWAIT_JOIN;

        // do not wipe hs, its key was copied into the session by adopt
        OPENSSL_cleanse(conn->hs.key, sizeof(conn->hs.key));

    }


    /* ===== OPENING REQUEST ===== */

    if (conn->state == PENDING_AWAIT_JOIN) {

        unsigned char plain[SH_MAX_PLAIN];
        size_t plain_len = 0;
        htttp_request_t req;
        int result;


        result = sh_recv(&conn->session, plain, sizeof(plain), &plain_len);

        if (result == SH_AGAIN) {

            return;

        }

        if (result != SH_OK) {

            drop_pending(conn, sh_strerror(result));

            return;

        }

        result = htttp_parse_request(plain, plain_len, &req);
        if (result != HTTTP_ERR_NONE) {

            send_status(conn, htttp_error_to_status(result));
            drop_pending(conn, "malformed opening request");

            return;

        }

        // the first message on a session must be JOIN, nothing else is addressable yet
        if (req.method != HTTTP_METHOD_JOIN) {

            send_status(conn, HTTTP_UNAUTHORIZED);
            drop_pending(conn, "first request was not JOIN");

            return;

        }

        route_join(conn, &req);

    }

}


/**
 * Load the server certificate and private key named in the config.
 *
 * Returns 0 on success, else -1.
 */
static int load_server_identity(void) {

    char cert_path[PATH_MAX];
    char key_path[PATH_MAX];
    int result;


    if (resolve_project_path(config.cert_path, cert_path, sizeof(cert_path)) == -1 ||
        resolve_project_path(config.key_path, key_path, sizeof(key_path)) == -1) {

        fprintf(stderr, "[!] tetrisd: certificate path too long\n");

        return -1;

    }

    result = sh_load_server_identity(cert_path, key_path, &priv_key, cert_pem, sizeof(cert_pem),
        &cert_pem_len);

    if (result != SH_OK) {

        fprintf(stderr, "[!] tetrisd: failed to load identity from %s and %s (%s)\n",
            cert_path, key_path, sh_strerror(result));
        fprintf(stderr, "[!] tetrisd: run ./scripts/gen_certs.sh to generate them\n");

        return -1;

    }


    return 0;

}


/**
 * Work out how long poll may sleep before the next handshake deadline expires.
 *
 * Returns milliseconds, or -1 to sleep indefinitely when nothing is pending.
 */
static int poll_timeout_ms(void) {

    time_t now;
    time_t soonest = 0;


    for (int i = 0; i < MAX_PENDING; i++) {

        if (pending[i].state == PENDING_FREE) {

            continue;

        }

        if (soonest == 0 || pending[i].deadline < soonest) {

            soonest = pending[i].deadline;

        }

    }

    // nothing pending, so only signals and new connections can wake us
    if (soonest == 0) {

        return -1;

    }

    now = time(NULL);

    // already expired, wake immediately to reap it
    if (soonest <= now) {

        return 0;

    }


    return (int) (soonest - now) * 1000;

}


/**
 * Drop any connection that has taken too long to finish its handshake.
 *
 * Without this a client could open connections and simply stop talking, holding slots forever.
 */
static void reap_expired_pending(void) {

    time_t now = time(NULL);


    for (int i = 0; i < MAX_PENDING; i++) {

        if (pending[i].state == PENDING_FREE) {

            continue;

        }

        if (pending[i].deadline <= now) {

            drop_pending(&pending[i], "handshake timed out");

        }

    }

}


/**
 * Build an absolute path from a project relative one.
 *
 * The daemon changes directory to the filesystem root, so relative paths from the config have to
 * be anchored to the project directory rather than the current one.
 *
 * Returns 0 on success, else -1.
 */
static int resolve_project_path(const char *relative, char *out, size_t out_size) {

    int len;
    char *project_dir;


    // an absolute path is already anchored
    if (relative != NULL && relative[0] == '/') {

        len = snprintf(out, out_size, "%s", relative);

        return (len < 0 || (size_t) len >= out_size) ? -1 : 0;

    }

    project_dir = get_project_dir();
    if (project_dir == NULL) {

        return -1;

    }

    len = snprintf(out, out_size, "%s/%s", project_dir, relative);


    return (len < 0 || (size_t) len >= out_size) ? -1 : 0;

}


/**
 * Route a JOIN request to a room worker, creating the room if it does not exist yet.
 *
 * On success the client socket and its session key are handed to the worker over SCM_RIGHTS and
 * the master forgets the connection entirely.
 */
static void route_join(pending_conn_t *conn, const htttp_request_t *req) {

    client_handoff_t handoff;
    char msg[LOG_RECORD_MAXMSG];

    // player identities are assigned by the server, never taken from the client
    static uint32_t next_player_id = 1;

    uint32_t player_id;
    room_slot_t *room;
    uint32_t room_id = 0;


    if (htttp_parse_room_path(req->path, &room_id) != HTTTP_ERR_NONE) {

        send_status(conn, HTTTP_NOT_FOUND);
        drop_pending(conn, "unparseable room path");

        return;

    }

    room = get_room_by_id(room_id);

    // first player to ask for a room brings it into existence
    if (room == NULL) {

        if (create_room(room_id) == -1) {

            send_status(conn, HTTTP_INTERNAL_ERROR);
            drop_pending(conn, "room creation failed");

            return;

        }

        room = get_room_by_id(room_id);

        if (room == NULL) {

            send_status(conn, HTTTP_INTERNAL_ERROR);
            drop_pending(conn, "room vanished after creation");

            return;

        }

    }

    // a room holds exactly one player, so a second joiner is a conflict
    if (room->has_client) {

        send_status(conn, HTTTP_CONFLICT);
        drop_pending(conn, "room already occupied");

        return;

    }

    memset(&handoff, 0, sizeof(handoff));
    handoff.room_id = room_id;
    handoff.player_id = next_player_id++;
    memcpy(handoff.key, conn->session.key, SH_KEY_LEN);

    // keep a copy for logging, the struct is wiped before then because it holds the session key
    player_id = handoff.player_id;

    // the worker needs the key to decrypt anything further on this socket
    if (send_fd(room->worker_sock, conn->session.fd, &handoff, sizeof(handoff)) == -1) {

        OPENSSL_cleanse(&handoff, sizeof(handoff));

        send_status(conn, HTTTP_INTERNAL_ERROR);
        drop_pending(conn, "handoff to room worker failed");

        return;

    }

    OPENSSL_cleanse(&handoff, sizeof(handoff));

    room->has_client = 1;

    snprintf(msg, sizeof(msg),
        "tetrisd: handed client (player %u) on fd %d to room %u worker (pid %d)",
        player_id, conn->session.fd, room_id, room->worker_pid);
    emit_log(LOG_INFO, msg);

    // the worker owns the socket now, the master must release its own copy
    sh_close(&conn->session);

    memset(conn, 0, sizeof(*conn));
    conn->state = PENDING_FREE;
    conn->fd = -1;

}


/**
 * Send a bare status response over an established session, best effort.
 *
 * Used only for failures the master itself decides, before any worker is involved.
 */
static void send_status(pending_conn_t *conn, int status) {

    unsigned char out[SH_MAX_PLAIN];
    size_t out_len = 0;
    htttp_response_t res;


    if (conn == NULL || conn->state != PENDING_AWAIT_JOIN) {

        return;

    }

    htttp_response_init(&res, status);

    if (htttp_serialise_response(&res, out, sizeof(out), &out_len) != HTTTP_ERR_NONE) {

        return;

    }

    // the connection is being torn down regardless, so a failed send needs no handling
    (void) sh_send(&conn->session, out, out_len);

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

                    // reset room slot, the room is free for a new player to claim
                    room->room_id = 0;
                    room->worker_pid = 0;
                    room->has_client = 0;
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
                        "\nroom %u, pid %d, %s", rooms[i].room_id, rooms[i].worker_pid,
                        rooms[i].has_client ? "occupied" : "empty");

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
    char startup[LOG_RECORD_MAXMSG];


    /* ===== CONFIG ===== */

    // load config to config global variable
    load_config(&config);


    /* ===== IDENTITY ===== */

    // load certificate and key before detaching, so a missing or unreadable file is reported on
    // the terminal rather than disappearing into the log
    if (load_server_identity() == -1) {

        return EXIT_FAILURE;

    }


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

    // bind the public TCP port clients connect to
    listen_fd = create_listener(config.listen_port, LISTEN_BACKLOG);
    if (listen_fd == -1) {

        send_daemon_status(errno);
        return EXIT_FAILURE;

    }

    // no pending connections yet
    for (int i = 0; i < MAX_PENDING; i++) {

        pending[i].state = PENDING_FREE;
        pending[i].fd = -1;

    }


    /* ===== EVENT LOOP ===== */

    // notify daemon ready status
    // daemon is now fully reliant on logs for error reporting
    send_daemon_status(0);

    snprintf(startup, sizeof(startup), "tetrisd: hello world! listening on port %u",
        (unsigned) config.listen_port);
    emit_log(LOG_INFO, startup);

    // loop until terminated by signal
    while(stay_alive) {


        /* ===== POLL SET ===== */

        // rebuilt every iteration because the pending table changes as clients come and go
        memset(pfds, 0, sizeof(pfds));

        pfds[PFD_SIGNAL].fd = sigfd;
        pfds[PFD_SIGNAL].events = POLLIN;

        pfds[PFD_LISTEN].fd = listen_fd;
        pfds[PFD_LISTEN].events = POLLIN;

        for (int i = 0; i < MAX_PENDING; i++) {

            // poll ignores negative descriptors, so free slots cost nothing
            pfds[PFD_FIXED + i].fd = pending[i].state == PENDING_FREE ? -1 : pending[i].fd;
            pfds[PFD_FIXED + i].events = POLLIN;

        }


        /* ===== POLLING ===== */

        // kernel puts daemon to sleep until an event, or until the next handshake deadline
        n = poll(pfds, PFDS_COUNT, poll_timeout_ms());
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


        /* ===== LISTENER HANDLER ===== */

        // poll() reported an incoming connection
        if (pfds[PFD_LISTEN].revents & POLLIN) {

            handle_listener();

        }


        /* ===== PENDING CONNECTION HANDLER ===== */

        for (int i = 0; i < MAX_PENDING; i++) {

            if (pending[i].state == PENDING_FREE) {

                continue;

            }

            // a hung-up peer will never finish, drop it without trying to read
            if (pfds[PFD_FIXED + i].revents & (POLLHUP | POLLERR)) {

                drop_pending(&pending[i], "peer hung up");
                continue;

            }

            if (pfds[PFD_FIXED + i].revents & POLLIN) {

                handle_pending(&pending[i]);

            }

        }


        /* ===== DEADLINES ===== */

        reap_expired_pending();

    }


    /* ===== SHUTDOWN ===== */

    emit_log(LOG_INFO, "tetrisd: goodbye cruel world!");

    // close any half-finished connections before going away
    for (int i = 0; i < MAX_PENDING; i++) {

        drop_pending(&pending[i], "server shutting down");

    }

    destroy_lobby(lobby);

    unlink(PID_PATH);

    close(listen_fd);
    close(sigfd);

    EVP_PKEY_free(priv_key);


    return EXIT_SUCCESS;

}