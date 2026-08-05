#include "builtins.h"
#include "rc.h"
#include "shell.h"


/**
 * Main function and command handler for shell execution.
 */
int main(void) {

    // define char array to store command and arguments
    char *cmd[MAX_ARGS];


    /* ===== STARTUP ===== */

    // store shell startup directory
    init_shell_dir();

    // run rc file
    run_rc();


    /* ===== EXECUTION LOOP ===== */

    // infinite loop to stay aliveeeee
    while (1) {

        // display prompt
        type_prompt();

        // read command from user, stop on EOF
        if (read_command(cmd) < 0) {

            printf("\n");

            // free up memory allocated for cmd
            free_cmd(cmd);

            break;

        } 

        // ignore empty command
        if (cmd[0] == NULL) {

            // free up memory allocated for cmd
            free_cmd(cmd);

            continue;

        }

        // run command as built-in or child process
        int result = dispatch(cmd);

        // handle exit command
        if (result == BUILTIN_EXIT_SHELL) {

            // free up memory allocated for cmd
            free_cmd(cmd);

            break;

        }

    }


    return EXIT_SUCCESS;
    
}