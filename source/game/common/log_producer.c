#include "common/log_producer.h"


/* ===== GLOBAL VARIABLES ===== */

static pthread_mutex_t accounting_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t drops[LOG_MQ_PRIO_COUNT] = {0};
static mqd_t mq_writer = (mqd_t) -1;
static uint32_t sequence[LOG_MQ_PRIO_COUNT] = {0};


/* ===== FUNCTIONS ===== */

/**
 * Send logs record to message queue.
 */
void emit_log(log_level_t level, const char *msg) {

    log_record_t record;


    reserve_log_record(&record, level, msg);
    send_log_record(&record);

}

/**
 * Map logs level to logs message queue priority.
 */
log_mq_prio_t level_to_priority(log_level_t level) {

    switch (level) {

        case LOG_ERROR:

        case LOG_WARN:

            return LOG_PRIO_HIGH;


        case LOG_DEBUG:

        case LOG_INFO:

        default:

            return LOG_PRIO_LOW;

    }

}


/**
 * Reserve next sequence number and current drops count to build logs record.
 */
void reserve_log_record(log_record_t *record, log_level_t level, const char *msg) {

    log_mq_prio_t prio;


    // get priority
    prio = level_to_priority(level);

    // acquire mutex
    pthread_mutex_lock(&accounting_lock);


    /* ===== CRITICAL SECTION ===== */

    // reserve sequence number and drops count to build log record
    // truncates message to LOG_RECORD_MAXMSG - 1
    build_log_record(record, level, sequence[prio], drops[prio], msg);

    // update sequence number
    sequence[prio]++;


    // release mutex
    pthread_mutex_unlock(&accounting_lock);

}


/**
 * Reset all drop counts and sequence numbers for producer.
 */
void reset_log_producer(void) {

    // acquire mutex
    pthread_mutex_lock(&accounting_lock);


    /* ===== CRITICAL SECTION ===== */

    // reset drops count and sequence number for all priorities
    for (int i = 0; i < LOG_MQ_PRIO_COUNT; i++) {

        drops[i] = 0;
        sequence[i] = 0;

    }


    // release mutex
    pthread_mutex_unlock(&accounting_lock);

}


/**
 * Send built and reserved logs record to logs message queue.
 *
 * Returns 0 on success, else -1.
 */
int send_log_record(const log_record_t *record) {

    /* ===== LAZY OPEN ===== */

    // open message queue writer if not already open
    if (mq_writer == (mqd_t) -1) {

        mq_writer = open_log_mq_writer();
        if (mq_writer == (mqd_t) -1) {

            update_log_discard(record->level);
            return -1;

        }

    }


    /* ===== SEND RECORD ===== */

    // send record to logs message queue
    if (write_log_mq(mq_writer, (const char *) record, sizeof(*record), 
        level_to_priority(record->level)) == -1) {

        update_log_discard(record->level);
        return -1;

    }


    return 0;

}


/**
 * On reserved record discard from buffer pool (evict or pop layer), update drops count.
 */
void update_log_discard(log_level_t level) {

    log_mq_prio_t prio;


    // get priority
    prio = level_to_priority(level);

    // acquire mutex
    pthread_mutex_lock(&accounting_lock);


    /* ===== CRITICAL SECTION ===== */

    // update drops count
    drops[prio]++;


    // release mutex
    pthread_mutex_unlock(&accounting_lock);

}


/**
 * On unreserved record drop at push layer, consume next sequence number and update drops count.
 */
void update_log_drop(log_level_t level) {

    log_mq_prio_t prio;


    // get priority
    prio = level_to_priority(level);

    // acquire mutex
    pthread_mutex_lock(&accounting_lock);


    /* ===== CRITICAL SECTION ===== */

    // update drops count and sequence number
    drops[prio]++;
    sequence[prio]++;


    // release mutex
    pthread_mutex_unlock(&accounting_lock);

}