#include "tetrislogd.h"


#define DROPS_SUMMARY_INTERVAL 30
#define SPAWN_TIMEOUT 5

#define MAX_PRODUCERS 64

#define PFD_MQ 0
#define PFD_SIGNAL 1
#define PFD_TIMER 2
#define PFDS_COUNT 3

typedef struct {
    pid_t pid;
    uint32_t last_drops[LOG_MQ_PRIO_COUNT];
    uint32_t last_sequence[LOG_MQ_PRIO_COUNT];
    uint32_t last_use;
} producer_slot_t;


/* ===== GLOBAL VARIABLES ===== */

static uint32_t interval_producer;
static uint32_t interval_total;
static uint64_t lru_clock;

static int logfd;

static producer_slot_t producers[MAX_PRODUCERS];

char log_path[PATH_MAX];
const char *PID_PATH = "/tmp/tetrislogd.pid";
const char *WORK_DIR = "/";

int stay_alive = 1;


/* ===== HELPER PROTOTYPES ===== */

static int build_log_path(void);
static sigset_t build_signal_block(void);
static int create_log_dir(void);
static int create_signalfd(void);
static int create_timerfd(void);
static const char *get_level_name(log_level_t level);
static producer_slot_t *get_producer_slot(pid_t pid);
static void handle_drops(log_record_t record, unsigned int prio, producer_slot_t *producer);
static int handle_message(mqd_t mqfd);
static void handle_signal(int sigfd);
static void handle_timer(int tfd);
static void write_log_line(log_level_t level, const char *msg);


/* ===== HELPERS ===== */

/**
 * Build log file path and store in LOG_PATH global variable. Must only be called before detaching 
 * from terminal.
 * 
 * Returns 0 on success, else -1.
 */
static int build_log_path(void) {

    config_t config;
    size_t len;
    char *project_dir;


    // get project directory
    project_dir = get_project_dir();
    if (project_dir == NULL) {

        fprintf(stderr, "[!] tetrislogd: failed to get project directory\n");
        return -1;

    }

    // load config to get LOG_PATH environment variable
    load_config(&config);

    // build log path from project directory and LOG environment variable
    len = snprintf(log_path, sizeof(log_path), "%s/%s", project_dir, 
        config.log_path);
    if (len >= sizeof(log_path)) {

        fprintf(stderr, "[!] tetrislogd: LOG environment variable too long\n");
        return -1;

    }


    return 0;

}


/**
 * Build signal mask and block signals. Handles SIGHUP, SIGINT, and SIGTERM.
 * 
 * Returns signal mask.
 */
static sigset_t build_signal_block(void) {

    sigset_t mask;


    // initialise empty signal set
    sigemptyset(&mask);

    // block SIGHUP, SIGINT, and SIGTERM
    sigaddset(&mask, SIGHUP);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigprocmask(SIG_BLOCK, &mask, NULL);


    return mask;

}


/**
 * Create log directory if not already existing. Must be called only after build_log_path() has run.
 *
 * Returns 0 on success, else -1.
 */
static int create_log_dir(void) {

    char *dir;
    char path_buffer[PATH_MAX];


    // guard against empty LOG_PATH
    if (log_path[0] == '\0') {

        fprintf(stderr, 
            "[!] tetrislogd: LOG_PATH not set\n");
        return -1;

    }

    // copy over LOG_PATH to buffer in case dirname() modifies argument
    snprintf(path_buffer, sizeof(path_buffer), "%s", log_path);
    
    // get log directory
    dir = dirname(path_buffer);

    // make log directory if not already existing
    if (mkdir(dir, 0750) == -1 && errno != EEXIST) {

        fprintf(stderr, 
            "[!] tetrislogd: failed to create log directory '%s' (%s)\n", dir, 
            strerror(errno));
        return -1;

    }


    return 0;

}


/**
 * Convert signals to signal file descriptor to be polled and handled in event loop. Handles 
 * SIGHUP, SIGINT, and SIGTERM.
 * 
 * Returns signal file descriptor on success, else -1.
 */
static int create_signalfd(void) {

    sigset_t mask;


    mask = build_signal_block();

    return signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);

}


/**
 * Create timer file descriptor set to DROPS_SUMMARY_INTERVAL to be polled and handled in event 
 * loop.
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
    its.it_interval.tv_sec = DROPS_SUMMARY_INTERVAL;
    its.it_value.tv_sec = DROPS_SUMMARY_INTERVAL;
    if (timerfd_settime(fd, 0, &its, NULL) == -1) {

        close(fd);
        return -1;

    }


    return fd;

}


/**
 * Convert log_level_t to name string.
 */
static const char *get_level_name(log_level_t level) {

    switch (level) {

        case LOG_DEBUG:

            return "DEBUG";
        
        
        case LOG_INFO:

            return "INFO";
        
        
        case LOG_WARN:

            return "WARN";


        case LOG_ERROR:

            return "ERROR";


        default:

            return "?????";

    }
    
}


/**
 * Get producer slot for pid.
 *
 * Returns producer slot of matching pid found if any, else allocates producer slot.
 */
static producer_slot_t *get_producer_slot(pid_t pid) {

    producer_slot_t *empty_slot = NULL;
    producer_slot_t *found_slot;
    producer_slot_t *lru_slot = &producers[0];


    // scan through all producers
    for (int i = 0; i < MAX_PRODUCERS; i++) {

        // producer slot of matching pid found
        if (producers[i].pid == pid) {

            return &producers[i];

        }

        // first empty producer slot found
        if (producers[i].pid == 0 && empty_slot == NULL) {

            empty_slot = &producers[i];

        }

        // lower last_use producer slot found
        if (producers[i].last_use < lru_slot->last_use) {

            lru_slot = &producers[i];

        }

    }

    // get empty slot if any, else evict by lowest LRU
    found_slot = empty_slot ? empty_slot : lru_slot;
    found_slot->pid = pid;
    

    return found_slot;

}


/**
 * Account for drops and log drops summary.
 */
static void handle_drops(log_record_t record, unsigned int prio, producer_slot_t *p_slot) {

    uint32_t producer;
    uint32_t total;


    // check for count reset since last record
    if (record.drops < p_slot->last_drops[prio] || record.sequence <= p_slot->last_sequence[prio]) {

        // reset last counts
        p_slot->last_drops[prio] = 0;
        p_slot->last_sequence[prio] = 0;

    }

    // records dropped by producer
    producer = record.drops - p_slot->last_drops[prio];

    // sequence incrementing by more than 1 means records lost by consumer
    total = record.sequence > 0 ? record.sequence - p_slot->last_sequence[prio] - 1 : 0;

    // guard against producer somehow miscounting drops
    if (producer > total) {

        producer = total;

    }

    // update time interval counts
    interval_producer += producer;
    interval_total += total;

    // update counts
    p_slot->last_drops[prio] = record.drops;
    p_slot->last_sequence[prio] = record.sequence;

}


/**
 * Process and handle messages from message queue.
 * 
 * Returns 1 if message processed, 0 if queue empty, else -1.
 */
static int handle_message(mqd_t mqfd) {

    unsigned char buffer[LOG_MQ_MSGSIZE];
    int len;
    char line[LOG_RECORD_MAXMSG + 64];
    char msg_buffer[LOG_RECORD_MAXMSG + 1];
    ssize_t n;
    producer_slot_t *p_slot;
    unsigned int prio;
    log_record_t record;
    char timestamp[32];
    time_t timestamp_s;
    struct tm timestamp_tm;


    /* ===== RECEIVE MESSAGE ===== */

    // receive one message
    n = read_log_mq(mqfd, (char *) buffer, &prio);
    if (n == -1) {

        // handle empty queue
        if (errno == EAGAIN) {

            return 0;

        }

        write_log_line(LOG_ERROR, "failed to receive message from message queue");

        return -1;

    }

    // reject message if message size mismatched
    if (n != sizeof(log_record_t)) {

        write_log_line(LOG_ERROR, "received message has invalid message size");

        return -1;

    }


    /* ===== PARSE MESSAGE ===== */

    // copy buffer to record
    memcpy(&record, buffer, sizeof(record));

    // validate record signature
    if (record.signature != LOG_RECORD_SIGNATURE) {

        write_log_line(LOG_ERROR, "received message has invalid signature");

        return 1;

    }

    // validate record version
    if (record.version != LOG_RECORD_VERSION) {

        write_log_line(LOG_ERROR, "received message has invalid version");

        return 1;

    }

    // validate priority
    if (prio >= LOG_MQ_PRIO_COUNT) {

        write_log_line(LOG_ERROR, "received message has invalid priority");

        return 1;

    }

    // handle truncation
    len = record.msg_len > LOG_RECORD_MAXMSG ? LOG_RECORD_MAXMSG : record.msg_len;

    // copy record message to message buffer
    memcpy(msg_buffer, record.msg, len);
    msg_buffer[len] = '\0';


    /* ===== DROPS ACCOUNTING ===== */

    // get producer slot of record pid
    p_slot = get_producer_slot(record.pid);

    // update producer slot last use
    p_slot->last_use = ++lru_clock;

    // delegate to helper function for drops accounting
    handle_drops(record, prio, p_slot);


    /* ===== TIMESTAMP ===== */

    // get seconds since epoch from record
    timestamp_s = (time_t) record.timestamp_s;

    // get broken-down time representation
    gmtime_r(&timestamp_s, &timestamp_tm);

    // format timestamp
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%S", 
        &timestamp_tm);

    
    /* ===== LOG LINE ===== */

    // write to line buffer
    len = snprintf(line, sizeof(line), "%s - %s - %s\n", timestamp, 
        get_level_name(record.level), msg_buffer);
    if (len < 0) {

        return 1;

    }

    // handle truncation
    if ((size_t) len >= sizeof(line)) {

        len = sizeof(line) - 1;

    }

    // write to log file
    write(logfd, line, len);


    return 1;

}


/**
 * Process and handle signals from signal file descriptor.
 */
static void handle_signal(int sigfd) {

    ssize_t n;
    struct signalfd_siginfo si;


    // loop through pending signals
    while ((n = read(sigfd, &si, sizeof(si))) == (ssize_t) sizeof(si)) {

        // handle by signal number
        switch (si.ssi_signo) {

            case SIGHUP:

                ; // empty statement to ignore statement warning
                int fd;


                // open new log file
                fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0640);
                if (fd == -1) {

                    write_log_line(LOG_ERROR, 
                        "failed to open new log file for log rotation");

                    break;

                }

                // handle log rotate
                close(logfd);
                logfd = fd;

                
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

        write_log_line(LOG_ERROR, "failed to read pending signals");

    }

}


/**
 * Process and handle timer expirations from timer file descriptor.
 */
static void handle_timer(int tfd) {

    uint64_t expirations;
    ssize_t n;


    // read timer expirations
    n = read(tfd, &expirations, sizeof(expirations));
    if (n == -1) {

        write_log_line(LOG_ERROR, "failed to read timer expirations");

        return;

    }

    

    // write drops summary
    if (interval_total > 0) {

        char msg_buffer[LOG_RECORD_MAXMSG];


        snprintf(msg_buffer, sizeof(msg_buffer), 
            "dropped %u records (producer = %u, lost = %u)", interval_total, 
            interval_producer, interval_total - interval_producer);
        write_log_line(LOG_WARN, msg_buffer);

    }

    // reset interval counts
    interval_producer = 0;
    interval_total = 0;

}


/**
 * Write message into log.
 */
static void write_log_line(log_level_t level, const char *msg) {

    int len;
    char line[LOG_RECORD_MAXMSG + 64];
    char timestamp[32];
    time_t timestamp_s;
    struct tm timestamp_tm;


    /* ===== TIMESTAMP ===== */

    // get seconds since epoch
    timestamp_s = time(NULL);

    // get broken-down time representation
    gmtime_r(&timestamp_s, &timestamp_tm);

    // format timestamp
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%S", 
        &timestamp_tm);

    
    /* ===== LOG LINE ===== */

    // write to line buffer
    len = snprintf(line, sizeof(line), "%s - %s - %s\n", timestamp, 
        get_level_name(level), msg);
    if (len < 0) {

        return;

    }

    // handle truncation
    if ((size_t) len >= sizeof(line)) {

        len = sizeof(line) - 1;

    }

    // write to log file
    write(logfd, line, len);

}


/* ===== MAIN FUNCTION ===== */

int main(void) {

    mqd_t mqfd;
    int n;
    struct pollfd pfds[PFDS_COUNT];
    int sigfd = -1;
    int tfd = -1;


    /* ===== LOG PATH ===== */

    // build log file path, store in LOG_PATH global variable, and create log directory
    if (build_log_path() == -1 || create_log_dir()) {

        return EXIT_FAILURE;

    }


    /* ===== DAEMON SPAWN ===== */

    // block signals to survive setup
    build_signal_block();

    // only daemon survives this point onwards
    if (spawn_daemon("tetrislogd", WORK_DIR, PID_PATH, 
        SPAWN_TIMEOUT) == -1) {

        return EXIT_FAILURE;

    }


    /* ===== EVENT SOURCES ===== */

    // create message queue file descriptor
    mqfd = open_log_mq_reader();
    if (mqfd == -1) {

        send_daemon_status(errno);
        return EXIT_FAILURE;

    }

    // create signal file descriptor
    sigfd = create_signalfd();
    if (sigfd == -1) {

        send_daemon_status(errno);
        return EXIT_FAILURE;

    }

    // create timer file descriptor
    tfd = create_timerfd();
    if (tfd == -1) {

        send_daemon_status(errno);
        return EXIT_FAILURE;

    }

    // add event sources to poll file descriptors
    memset(pfds, 0, sizeof(pfds));
    pfds[PFD_MQ].fd = mqfd;
    pfds[PFD_MQ].events = POLLIN;
    pfds[PFD_SIGNAL].fd = sigfd;
    pfds[PFD_SIGNAL].events = POLLIN;
    pfds[PFD_TIMER].fd = tfd;
    pfds[PFD_TIMER].events = POLLIN;


    /* ===== LOG FILE ===== */

    // open log file
    logfd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0640);
    if (logfd == -1) {

        send_daemon_status(errno);
        return EXIT_FAILURE;

    }


    /* ===== EVENT LOOP ===== */

    // notify daemon ready status
    // daemon is now fully reliant on logs for error reporting
    send_daemon_status(0);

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

            write_log_line(LOG_ERROR, "failed to poll");

            stay_alive = 0;
            continue;

        }


        /* ===== MESSAGE QUEUE HANDLER ===== */

        // poll() reported message queue event
        if (pfds[PFD_MQ].revents & POLLIN) {

            // delegate to helper function to handle message
            handle_message(mqfd);

        }

    
        /* ===== SIGNAL HANDLER ===== */

        // poll() reported signal event
        if (pfds[PFD_SIGNAL].revents & POLLIN) {

            // delegate to helper function to handle signal
            handle_signal(sigfd);

        }


        /* ===== TIMER HANDLER ===== */

        // poll() reported timer event
        if (pfds[PFD_TIMER].revents & POLLIN) {

            // delegate to helper function to handle timer
            handle_timer(tfd);

        }

    }


    /* ===== SHUTDOWN ===== */

    // drain message queue
    for (int i = 0; i < LOG_MQ_MAXMSG; i++) {

        if (handle_message(mqfd) != 1) {

            break;

        }

    }

    unlink(PID_PATH);

    close(sigfd);
    close(tfd);
    close(logfd);

    if (close_log_mq(mqfd) == -1) {

        write_log_line(LOG_WARN, "failed to close message queue");

    }

    if (unlink_log_mq_reader() == -1) {

        write_log_line(LOG_WARN, "failed to unlink message queue");

    }

    
    return EXIT_SUCCESS;

}