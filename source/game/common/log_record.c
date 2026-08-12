#include "common/log_record.h"


/* ===== FUNCTIONS ===== */

/**
 * Build logs record. Truncates message to LOG_RECORD_MAXMSG - 1.
 */
void build_log_record(log_record_t *record, log_level_t level, uint32_t sequence, uint32_t drops, 
    const char *msg) {

    // set signature to default
    record->signature = LOG_RECORD_SIGNATURE;

    // set version to default
    record->version = LOG_RECORD_VERSION;

    // set level to argument
    record->level = level;

    // get and set seconds since epoch
    record->timestamp_s = time(NULL);

    // get and set pid of caller
    record->pid = getpid();

    // set sequence to argument
    record->sequence = sequence;

    // set drops to argument
    record->drops = drops;

    // copy over argument to message
    // truncates messages to LOG_RECORD_MAXMSG - 1
    snprintf(record->msg, sizeof(record->msg), "%s", msg);

    // get and set message length
    record->msg_len = strlen(record->msg);

}