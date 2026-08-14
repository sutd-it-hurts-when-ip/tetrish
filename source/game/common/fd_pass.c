#include "common/fd_pass.h"


/* ===== FUNCTIONS ===== */

/**
 * Receive file descriptor rights from different process using SCM_RIGHTS.
 *
 * Returns the number of payload bytes received on success, else -1. Callers need the count to know
 * how much of the payload buffer is meaningful, since the payload is arbitrary bytes rather than a
 * terminated string.
 */
int receive_fd(int sock, int *fd, void *payload, size_t payload_len) {

    struct cmsghdr *cmsg;
    char control_buffer[CMSG_SPACE(sizeof(int))];
    struct iovec iov;
    struct msghdr msg;
    ssize_t n;


    // zero out to remove garbage in unused fields
    memset(&control_buffer, 0, sizeof(control_buffer));
    memset(&msg, 0, sizeof(msg));

    // point I/O vector to payload
    iov.iov_base = payload;
    iov.iov_len = payload_len;

    // attach payload to message
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    // attach control buffer to message
    msg.msg_control = control_buffer;
    msg.msg_controllen = sizeof(control_buffer);

    // receive message through socket
    // retry if interrupted by signal
    do {

        n = recvmsg(sock, &msg, 0);

    } while (n == -1 && errno == EINTR);

    // handle receive error, and treat peer hang-up as failure rather than an empty payload
    if (n <= 0) {

        *fd = -1;
        return -1;

    }

    // refuse a message whose control data was cut short, the descriptor cannot be trusted
    if (msg.msg_flags & MSG_CTRUNC) {

        *fd = -1;
        return -1;

    }

    // validate first control message header
    cmsg = CMSG_FIRSTHDR(&msg);
    if (cmsg == NULL || cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS) {

        *fd = -1;
        return -1;

    }

    // copy file descriptor number to *fd
    memcpy(fd, CMSG_DATA(cmsg), sizeof(int));


    return (int) n;

}


/**
 * Send file descriptor rights to different process using SCM_RIGHTS.
 *
 * Returns 0 on success, else -1.
 */
int send_fd(int sock, int fd, const void *payload, size_t payload_len) {

    struct cmsghdr *cmsg;
    char control_buffer[CMSG_SPACE(sizeof(int))];
    struct iovec iov;
    struct msghdr msg;
    ssize_t n;


    // zero out to remove garbage in unused fields
    memset(&control_buffer, 0, sizeof(control_buffer));
    memset(&msg, 0, sizeof(msg));

    // point I/O vector to payload
    iov.iov_base = (void *) payload;
    iov.iov_len = payload_len;

    // attach payload to message
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    // attach control buffer to message
    msg.msg_control = control_buffer;
    msg.msg_controllen = sizeof(control_buffer);

    // get pointer to first control message header of control buffer
    cmsg = CMSG_FIRSTHDR(&msg);

    // set control message to pass file descriptor rights through SCM_RIGHTS socket
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;

    // copy file descriptor number to control message data
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(cmsg), &fd, sizeof(int));

    // send message through socket
    // retry if interrupted by signal
    do {

        n = sendmsg(sock, &msg, 0);

    } while (n == -1 && errno == EINTR);


    return n == -1 ? -1 : 0;

}