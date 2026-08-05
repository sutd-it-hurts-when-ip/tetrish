#include "builtins.h"


/* --- GLOBAL VARIABLES --- */

// environ global variable from C standard library
extern char **environ;


int builtin_env(char **cmd) {

    // remove unused parameter warning
    (void) cmd;


    /* --- GET ENVIRONMENT VARIABLES --- */

    //  print each environment variable
    for (char **env = environ; *env != NULL; env++) {

        printf("%s\n", *env);

    }


    return EXIT_SUCCESS;

}