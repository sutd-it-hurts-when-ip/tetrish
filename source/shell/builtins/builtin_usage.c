#include "builtins.h"


int builtin_usage(char **cmd) {

    // store built-in function
    const builtin *builtin_fn;


    /* --- HANDLE ARGUMENT --- */

    // check for no argument
    if (cmd[1] == NULL) {

        fprintf(stderr, "[!] Usage: '%s'.\n", get_builtin("usage")->usage);
        return EXIT_FAILURE;
        
    }


    /* --- SEND USAGE --- */

    // get built-in name from argument
    builtin_fn = get_builtin(cmd[1]);

    // check for invalid built-in name
    if (builtin_fn == NULL) {

        fprintf(stderr, "[!] Invalid built-in.\n");
        return EXIT_FAILURE;

    }

    // print usage of built-in
    printf("Usage: '%s'.\n", builtin_fn->usage);


    return EXIT_SUCCESS;

}