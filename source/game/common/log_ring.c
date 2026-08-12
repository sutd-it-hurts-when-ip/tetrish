#include "common/log_ring.h"


/* ===== HELPER PROTOTYPES ===== */

static int evict_log_ring(log_ring_t *ring);


/* ===== HELPERS ===== */

/**
 * Backtrace to find and evict latest low priority logs record. Caller must acquire logs buffer ring
 * mutex.
 *
 * Returns 0 if logs record was evicted, else -1 if no low priority logs record to evict.
 */
static int evict_log_ring(log_ring_t *ring) {

    size_t idx;
    log_level_t level;
    

    for (size_t i = 0; i < ring->count; i++) {

        // backtrace entries from before head to after tail to find latest low priority logs record
        idx = (ring->head - 1 - i + LOG_RING_SIZE) % LOG_RING_SIZE;

        // skip high priority logs record
        level = ring->entries[idx].level;
        if (level_to_priority(level) != LOG_PRIO_LOW) {

            continue;

        }

        // evict record by shifting newer entries back by one slot
        for (size_t j = 0; j < i; j++) {

            ring->entries[(idx + j) % LOG_RING_SIZE] = ring->entries[(idx + 1 + j) % LOG_RING_SIZE];

        }

        // update counts
        ring->count--;
        ring->head = (ring->head - 1 + LOG_RING_SIZE) % LOG_RING_SIZE;
        update_log_discard(level);


        return 0;

    }


    return -1;

}


/* ===== FUNCTIONS ===== */

/**
 * Initialise logs buffer ring.
 */
void init_log_ring(log_ring_t *ring) {

    ring->head = 0;
    ring->tail = 0;
    ring->count = 0;
    pthread_mutex_init(&ring->lock, NULL);
    pthread_cond_init(&ring->not_empty, NULL);

}


/**
 * Logshipper thread function to be called by pthread_create().
 */
void *log_shipper(void *arg) {

    log_record_t record;
    log_ring_t *ring = (log_ring_t *) arg;


    // ship logs records from logs buffer ring to logs message queue
    while(1) {

        pop_log_ring(ring, &record);
        send_log_record(&record);

    }


    return NULL;

}


/**
 * Pop logs record into *record. Blocks until logs record available to be popped.
 */
void pop_log_ring(log_ring_t *ring, log_record_t *record) {

    // acquire mutex
    pthread_mutex_lock(&ring->lock);

    // wait while logs buffer ring empty
    while (ring->count == 0) {

        pthread_cond_wait(&ring->not_empty, &ring->lock);

    }


    /* ===== CRITICAL SECTION ===== */

    // pop logs record into *record
    *record = ring->entries[ring->tail];

    // update counts
    ring->tail = (ring->tail + 1) % LOG_RING_SIZE;
    ring->count--;


    // release mutex
    pthread_mutex_unlock(&ring->lock);

}


/**
 * Build, reserve, and push logs record into logs buffer ring.
 */
void push_log_ring(log_ring_t *ring, log_level_t level, const char *msg) {

    log_record_t record;


    // acquire mutex
    pthread_mutex_lock(&ring->lock);


    /* ===== CRITICAL SECTION ===== */

    // handle logs buffer ring full
    if (ring->count == LOG_RING_SIZE) {

        // drop latest low priority record
        if (level_to_priority(level) == LOG_PRIO_LOW) {

            pthread_mutex_unlock(&ring->lock);
            update_log_drop(level);
            return;

        }

        // backtrace and drop latest low priority record
        if (evict_log_ring(ring) == -1) {

            pthread_mutex_unlock(&ring->lock);
            update_log_drop(level);
            return;

        }

    }

    // build and reserve logs record
    reserve_log_record(&record, level, msg);

    // push record to logs buffer ring
    ring->entries[ring->head] = record;
    ring->head = (ring->head + 1) % LOG_RING_SIZE;
    ring->count++;


    // wake any waiting pop_log_ring()
    pthread_cond_signal(&ring->not_empty);

    // release mutex
    pthread_mutex_unlock(&ring->lock);

}