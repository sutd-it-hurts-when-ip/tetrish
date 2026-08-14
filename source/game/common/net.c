#include "common/net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>


/* ===== FUNCTIONS ===== */

/**
 * Accept one pending connection, returning it ready for a poll driven handshake.
 *
 * The accepted socket is non-blocking from the outset so the master can never be stalled by a
 * client that connects and then goes quiet.
 *
 * Returns the client file descriptor on success, else -1. errno is EAGAIN when no connection was
 * waiting, which the caller should treat as normal.
 */
int accept_client(int listen_fd) {

    int fd;


    // accept4 sets both flags atomically, avoiding a window where the fd could leak across a fork
    do {

        fd = accept4(listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);

    } while (fd == -1 && errno == EINTR);


    return fd;

}


/**
 * Create a listening socket bound to every interface on port.
 *
 * Binding to INADDR_ANY rather than loopback is what allows a second machine on the same network
 * to reach the server.
 *
 * Returns the listening file descriptor on success, else -1.
 */
int create_listener(uint16_t port, int backlog) {

    struct sockaddr_in addr;
    int fd;
    int reuse = 1;


    fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd == -1) {

        return -1;

    }

    // allow an immediate restart while old connections linger in TIME_WAIT
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1) {

        close(fd);
        return -1;

    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) == -1) {

        close(fd);
        return -1;

    }

    if (listen(fd, backlog) == -1) {

        close(fd);
        return -1;

    }


    return fd;

}


/**
 * Write a peer's address and port into out, for logging.
 *
 * Returns 0 on success, else -1.
 */
int describe_peer(int fd, char *out, size_t out_size) {

    struct sockaddr_in addr;
    char ip[INET_ADDRSTRLEN];
    socklen_t len = sizeof(addr);


    if (out == NULL || out_size == 0) {

        return -1;

    }

    if (getpeername(fd, (struct sockaddr *) &addr, &len) == -1) {

        snprintf(out, out_size, "unknown");
        return -1;

    }

    if (inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof(ip)) == NULL) {

        snprintf(out, out_size, "unknown");
        return -1;

    }

    snprintf(out, out_size, "%s:%u", ip, (unsigned) ntohs(addr.sin_port));


    return 0;

}
