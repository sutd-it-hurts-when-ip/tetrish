#ifndef LOG_PRODUCER_H
#define LOG_PRODUCER_H

#include <mqueue.h>
#include <pthread.h>
#include <stdint.h>

#include "common/log_mq.h"
#include "common/log_record.h"

void emit_log(log_level_t level, const char *msg);
log_mq_prio_t level_to_priority(log_level_t level);
void reserve_log_record(log_record_t *record, log_level_t level, const char *msg);
void reset_log_producer(void);
int send_log_record(const log_record_t *record);
void update_log_discard(log_level_t level);
void update_log_drop(log_level_t level);

#endif