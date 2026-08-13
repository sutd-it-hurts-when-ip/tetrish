#ifndef LOG_MQ_H
#define LOG_MQ_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mqueue.h>
#include <stddef.h>
#include <sys/types.h>

#include "common/config.h"

#define LOG_MQ_MAXMSG 10
#define LOG_MQ_MSGSIZE 4096

typedef enum {
    LOG_PRIO_LOW = 0,
    LOG_PRIO_HIGH = 1,
    LOG_MQ_PRIO_COUNT
} log_mq_prio_t;

int close_log_mq(mqd_t mq);
mqd_t open_log_mq_reader(void);
mqd_t open_log_mq_writer(void);
ssize_t read_log_mq(mqd_t mq, char *buffer, unsigned int *prio);
int unlink_log_mq_reader(void);
int write_log_mq(mqd_t mq, const char *buffer, size_t len, unsigned int prio);

#endif