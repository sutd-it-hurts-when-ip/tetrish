#ifndef FD_PASS_H
#define FD_PASS_H

#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>

// receive_fd returns the payload byte count on success, send_fd returns 0. Both return -1 on error.
int receive_fd(int sock, int *fd, void *payload, size_t payload_len);
int send_fd(int sock, int fd, const void *payload, size_t payload_len);

#endif