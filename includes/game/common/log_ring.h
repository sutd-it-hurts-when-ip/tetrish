#ifndef LOG_RING_H
#define LOG_RING_H

#include <pthread.h>
#include <stddef.h>

#include "common/log_producer.h"
#include "common/log_record.h"

#define LOG_RING_SIZE 128

typedef struct {
    log_record_t entries[LOG_RING_SIZE];
    size_t head;
    size_t tail;
    size_t count;
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
} log_ring_t;

void init_log_ring(log_ring_t *ring);
void *log_shipper(void *arg);
void pop_log_ring(log_ring_t *ring, log_record_t *record);
void push_log_ring(log_ring_t *ring, log_level_t level, const char *msg);

#endif