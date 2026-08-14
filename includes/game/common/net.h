#ifndef NET_H
#define NET_H

#include <netinet/in.h>
#include <stdint.h>
#include <sys/socket.h>

int create_listener(uint16_t port, int backlog);
int accept_client(int listen_fd);
int describe_peer(int fd, char *out, size_t out_size);

#endif
