#include "builtins.h"


int builtin_tetris_up(char **cmd) {

    // remove unused parameter warning
    (void) cmd;

    char *tetrislogd_cmd[] = { "tetrislogd", NULL };
    char *tetrisd_cmd[] = { "tetrisd", NULL };


    /* --- LOGGER DAEMON --- */

    if (fork_off(tetrislogd_cmd) != EXIT_SUCCESS) {

        fprintf(stderr, "[!] tetris-up: tetrislogd failed to start\n");
        return EXIT_FAILURE;

    }


    /* --- GAME DAEMON --- */

    if (fork_off(tetrisd_cmd) != EXIT_SUCCESS) {

        fprintf(stderr, "[!] tetris-up: tetrisd failed to start\n");
        return EXIT_FAILURE;

    }


    return EXIT_SUCCESS;

}