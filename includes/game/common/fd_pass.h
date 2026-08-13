#ifndef FD_PASS_H
#define FD_PASS_H

#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>

int receive_fd(int sock, int *fd, void *payload, size_t payload_len);
int send_fd(int sock, int fd, const void *payload, size_t payload_len);

#endif