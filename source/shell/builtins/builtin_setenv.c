#include "builtins.h"


int builtin_setenv(char** cmd) {

    // store pointer to '=' separator
    char *separator;


    /* --- HANDLE ARGUMENT --- */

    // check for no argument
    if (cmd[1] == NULL || (separator = strchr(cmd[1], '=')) == NULL) {

        fprintf(stderr, "[!] Usage: '%s'.\n", get_builtin("setenv")->usage);
        return EXIT_FAILURE;

    }


    /* --- SET ENVIRONMENT VARIABLE --- */

    // change separator to null-terminator
    *separator = '\0';

    // set environment variable using split key and value
    if (setenv(cmd[1], separator + 1, 1) != 0) {

        perror("[!] setenv");
        return EXIT_FAILURE;

    }


    return EXIT_SUCCESS;

}