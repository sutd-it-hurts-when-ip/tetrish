#include "builtins.h"


int builtin_exit(char **cmd) {

    // remove unused parameter warning
    (void) cmd;


    return BUILTIN_EXIT_SHELL;

}