#include "builtins.h"


/* --- GLOBAL VARIABLES --- */

// store array of built-ins
static const builtin builtins[] = {
    { "cd", "Changes the current directory of the shell to the specified path. If no path is given, it defaults to the user's home directory.", "cd [dir]", builtin_cd },
    { "env", "Lists all the environment variables currently set in the shell.", "env", builtin_env },
    { "exit", "Exits the shell.", "exit", builtin_exit },
    { "help", "List all builtin commands in the shell.", "help", builtin_help },
    { "setenv", "Sets or modifies an environment variable for this shell session.", "setenv <key>=<value>", builtin_setenv },
    { "tetris-up", "Launches tetrislogd then tetrisd.", "tetris-up", builtin_tetris_up },
    { "unsetenv", "Removes an environment variable from the shell.", "unsetenv <key>", builtin_unsetenv },
    { "usage", "Provides a brief usage guide for the shell and its built-in command.", "usage <built-in>", builtin_usage }
};


/* --- INDEX FUNCTIONS --- */

/**
 * Get built-in by command name, else NULL if no match found.
 */
const builtin *get_builtin(const char *name) {

    // loop through each index of builtins array
    for (size_t i = 0; i < get_builtins_count(); i++) {

        // return builtin object if command name match found
        if (strcmp(builtins[i].name, name) == 0) {

            return &builtins[i];

        }

    }

    return NULL;

}


/**
 * Get pointer to array of built-ins.
 */
const builtin *get_builtins(void) {

    return builtins;

}


/**
 * Get built-ins count for indexing.
 */
size_t get_builtins_count(void) {

    return sizeof(builtins) / sizeof(builtin);

}