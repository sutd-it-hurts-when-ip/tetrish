#include "common/log_mq.h"


/* ===== GLOBAL VARIABLES ===== */

static char log_mq_name[PATH_MAX];


/* ===== HELPER PROTOTYPES ===== */

static char *get_log_mq_name(void);


/* ===== HELPERS ===== */

static char *get_log_mq_name(void) {

    config_t config;


    // return early if log_mq_name already cached
    if (log_mq_name[0] != '\0') {

        return log_mq_name;

    }

    // load config to get LOG_IPC environment variable
    load_config(&config);
    snprintf(log_mq_name, sizeof(log_mq_name), "%s", config.log_ipc);


    return log_mq_name;

}


/* ===== FUNCTIONS ===== */

/**
 * Close logs message queue.
 *
 * Returns 0 on success, else -1.
 */
int close_log_mq(mqd_t mq) {

    return mq_close(mq);
        
}


/**
 * Create logs message queue if not already existing and open logs message queue with read access.
 * 
 * Returns logs message queue on success, else -1.
 */
mqd_t open_log_mq_reader(void) {

    mqd_t mq;
    struct mq_attr attr;


    // set maxmsg and msgsize attributes
    attr.mq_maxmsg = LOG_MQ_MAXMSG;
    attr.mq_msgsize = LOG_MQ_MSGSIZE;

    // create message queue if not already existing
    // existing message queue throws EEXIST
    mq = mq_open(get_log_mq_name(), O_RDONLY | O_CREAT | O_EXCL | O_NONBLOCK, 0600, 
        &attr);
    if (mq == -1) {

        // handle actual errors
        if (errno != EEXIST) {

            return (mqd_t) -1;

        }

        // check existing message queue for msgsize mismatch
        mq = mq_open(get_log_mq_name(), O_RDONLY | O_NONBLOCK);
        if (mq == -1 || mq_getattr(mq, &attr) == -1 || 
            attr.mq_msgsize != LOG_MQ_MSGSIZE) {

            return (mqd_t) -1;

        }

    }


    return mq;

}


/**
 * Open logs message queue with write access.
 * 
 * Returns logs message queue on success, else -1. ENOENT means reader not up yet; caller to retry.
 */
mqd_t open_log_mq_writer(void) {

    return mq_open(get_log_mq_name(), O_WRONLY | O_NONBLOCK);

}


/**
 * Receive one record from logs message queue and places it in buffer to be read.
 * 
 * Returns number of bytes in received message on success, else -1.
 */
ssize_t read_log_mq(mqd_t mq, char *buffer, unsigned int *prio) {

    ssize_t n;


    // receive one record from message queue
    // retry if interrupted by signal
    do {

        n = mq_receive(mq, buffer, LOG_MQ_MSGSIZE, prio);

    } while (n == -1 && errno == EINTR);


    return n;

}


/**
 * Unlink logs message queue.
 *
 * Returns 0 on success, else -1.
 */
int unlink_log_mq_reader(void) {

    return mq_unlink(get_log_mq_name());

}


/**
 * Send one record to logs message queue.
 *
 * Returns 0 on success, else -1.
 */
int write_log_mq(mqd_t mq, const char *buffer, size_t len, unsigned int prio) {

    int n;


    // send one record to message queue
    // retry if interrupted by signal
    do {

        n = mq_send(mq, buffer, len, prio);

    } while (n == -1 && errno == EINTR);


    return n;

}