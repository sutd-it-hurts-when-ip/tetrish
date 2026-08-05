#include "builtins.h"


int builtin_unsetenv(char **cmd) {

    /* --- HANDLE ARGUMENT --- */

    // check for no argument
    if (cmd[1] == NULL) {

        fprintf(stderr, "[!] Usage: '%s'.\n", get_builtin("unsetenv")->usage);
        return EXIT_FAILURE;

    }


    /* --- UNSET ENVIRONMENT VARIABLE --- */

    // unset environment variable using key
    if (unsetenv(cmd[1]) != 0) {

        perror("[!] unsetenv");
        return EXIT_FAILURE;

    }


    return EXIT_SUCCESS;

}