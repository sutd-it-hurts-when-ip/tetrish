#include "builtins.h"


int builtin_help(char **cmd) {

    // remove unused parameter warning
    (void) cmd;
    

    // store pointer to array of built-ins
    const builtin *builtins;


    /* --- SEND HELP --- */

    printf("\n");

    // print name and desc of each built-in
    builtins = get_builtins();
    for (size_t i = 0; i < get_builtins_count(); i++) {

        printf("%-10s %s\n", builtins[i].name, builtins[i].desc);

    }

    printf("\n");


    return EXIT_SUCCESS;

}