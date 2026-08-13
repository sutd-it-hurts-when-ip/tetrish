#include "common/lobby.h"


#define LOBBY_NAME "/tetrisd_lobby"


/* ===== FUNCTIONS ===== */

/**
 * Create lobby in shared memory and map it to process memory.
 * 
 * Returns pointer to lobby.
 */
lobby_t *create_lobby(void) {

    int fd;
    lobby_t *lobby;


    // unlink stale shared memory segment if any
    shm_unlink(LOBBY_NAME);

    // get shared memory file descriptor
    fd = shm_open(LOBBY_NAME, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd == -1) {

        return NULL;

    }

    // resize shared memory to fit lobby_t
    if (ftruncate(fd, sizeof(lobby_t)) == -1) {

        close(fd);
        shm_unlink(LOBBY_NAME);
        return NULL;

    }

    // map shared memory file descriptor into process memory
    lobby = mmap(NULL, sizeof(lobby_t), PROT_READ | PROT_WRITE, 
        MAP_SHARED, fd, 0);
    close(fd);

    if (lobby == MAP_FAILED) {

        shm_unlink(LOBBY_NAME);
        return NULL;

    }


    // zero out
    memset(lobby, 0, sizeof(lobby_t));


    return lobby;

}


/**
 * Unmap lobby from process memory and unlink from shared memory.
 */
void destroy_lobby(lobby_t *lobby) {

    munmap(lobby, sizeof(lobby_t));
    shm_unlink(LOBBY_NAME);

}


/**
 * Get lobby from shared memory and map it to process memory.
 *
 * Returns pointer to lobby on success, else NULL.
 */
lobby_t *get_lobby(void) {

    int fd;
    lobby_t *lobby;


    // get shared memory file descriptor
    fd = shm_open(LOBBY_NAME, O_RDWR, 0600);
    if (fd == -1) {

        return NULL;

    }

    // map shared memory file descriptor into process memory
    lobby = mmap(NULL, sizeof(lobby_t), PROT_READ | PROT_WRITE, 
        MAP_SHARED, fd, 0);
    close(fd);

    if (lobby == MAP_FAILED) {

        return NULL;

    }


    return lobby;

}