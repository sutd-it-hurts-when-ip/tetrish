#ifndef LOG_RECORD_H
#define LOG_RECORD_H

#include <stdint.h>

#define LOG_RECORD_MAXMSG 256
#define LOG_RECORD_SIGNATURE 0x544Cu
#define LOG_RECORD_VERSION 1u

typedef enum {
    LOG_DEBUG,
    LOG_INFO,
    LOG_WARN,
    LOG_ERROR
} log_level_t;

typedef struct {
    uint16_t signature;
    uint16_t version;
    uint8_t level;
    uint64_t timestamp_s;
    uint32_t pid;
    uint32_t sequence;
    uint32_t drops;
    uint16_t msg_len;
    char msg[LOG_RECORD_MAXMSG];
} log_record_t;

#endif