#include "common/garbage.h"


#define GARBAGE_PATH "/tetris-garbage"


/* ===== HELPER PROTOTYPES ===== */

static void build_garbage_name(char *out, size_t out_size, uint32_t room_id);


/* ===== HELPERS ===== */

/**
 * Build garbage name from GARBAGE_PATH and room_id.
 */
static void build_garbage_name(char *out, size_t out_size, uint32_t room_id) {

    snprintf(out, out_size, "%s-%u", GARBAGE_PATH, room_id);

}


/* ===== FUNCTIONS ===== */

/**
 * Close and unlink room garbage inbox. Only the room should call upon itself.
 */
int close_garbage_inbox(mqd_t inbox, uint32_t room_id) {

    char name[NAME_MAX];
    int out = 0;


    // close garbage inbox
    if (mq_close(inbox) == -1) {

        out = -1;

    }

    // unlink garbage queue
    build_garbage_name(name, sizeof(name), room_id);
    if (mq_unlink(name) == -1) {

        out = -1;

    }


    return out;

}


/**
 * Create, if not already existing, and open room garbage inbox.
 */
mqd_t open_garbage_inbox(uint32_t room_id) {

    struct mq_attr attr;
    mqd_t mq;
    char name[NAME_MAX];


    // build garbage queue name
    build_garbage_name(name, sizeof(name), room_id);

    // set maxmsg and msgsize attributes
    attr.mq_maxmsg = GARBAGE_MQ_MAXMSG;
    attr.mq_msgsize = sizeof(garbage_event_t);

    // create garbage inbox if not already existing
    // existing garbage inbox throws EEXIST
    mq = mq_open(name, O_RDONLY | O_CREAT | O_EXCL | O_NONBLOCK, 0600, &attr);
    if (mq == -1) {

        // handle actual errors
        if (errno != EEXIST) {

            return (mqd_t) -1;

        }

        // check existing message inbox for msgsize mismatch
        mq = mq_open(name, O_RDONLY | O_NONBLOCK);
        if (mq == -1 || mq_getattr(mq, &attr) == -1 || 
            attr.mq_msgsize != sizeof(garbage_event_t)) {

            return (mqd_t) -1;

        }

    }


    return mq;

}


/**
 * Pick random active room from lobby excluding self_room_id.
 * 
 * Returns room id, else 0 if no other active rooms exist.
 */
uint32_t pick_other_room(lobby_t *lobby, uint32_t self_room_id) {

    int count = 0;
    uint32_t others[MAX_ROOMS];
    uint32_t room_id;


    // scan through all rooms
    for (int i = 0; i < MAX_ROOMS; i++) {

        room_id = lobby->rooms[i].room_id;

        // count room if not empty and not self
        if (room_id != 0 && room_id != self_room_id) {

            others[count] = room_id;
            count++;

        }

    }

    // handle no other active rooms
    if (count == 0) {

        return 0;

    }


    return others[rand() % count];

}


/**
 * Receive one queued garbage event from room garbage inbox.
 *
 * Returns 0 on success, else -1 (including empty inbox).
 */
int receive_garbage(mqd_t inbox, garbage_event_t *garbage) {

    ssize_t n;


    // receive one garbage event from garbage inbox
    // retry if interrupted by signal
    do {

        n = mq_receive(inbox, (char *) garbage, sizeof(*garbage), 
            NULL);

    } while (n == -1 && errno == EINTR);


    return n == sizeof(*garbage) ? 0 : -1;

}


/**
 * Send one garbage event to target room garbage inbox.
 *
 * Returns 0 on success, else -1.
 */
int send_garbage(uint32_t from_room_id, uint32_t to_room_id, uint32_t lines) {

    garbage_event_t garbage;
    mqd_t mq;
    int n;
    char name[NAME_MAX];


    // open garbage inbox of target room
    build_garbage_name(name, sizeof(name), to_room_id);
    mq = mq_open(name, O_WRONLY | O_NONBLOCK);
    if (mq == -1) {

        return -1;

    }

    // build garbage event
    garbage.from_room_id = from_room_id;
    garbage.lines = lines;

    // send garbage event to target room garbage inbox
    // retry if interrupted by signal
    do {

        n = mq_send(mq, (const char *) &garbage, sizeof(garbage), 0);

    } while (n == -1 && errno == EINTR);


    mq_close(mq);

    return n;

}