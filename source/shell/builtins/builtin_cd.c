#include "builtins.h"


int builtin_cd(char **cmd) {

    // store destination directory
    const char *dest_dir;


    /* --- GET DESTINATION --- */

    // get destination directory from command argument
    if (cmd[1] != NULL) {

        dest_dir = cmd[1];

    // default destination directory to user home directory
    } else {

        dest_dir = getenv("HOME");

        // check for no home directory set
        if (dest_dir == NULL) {

            fprintf(stderr, "[!] cd: HOME not set.\n");
            return EXIT_FAILURE;

        }

    }

    
    /* --- CHANGE DIRECTORY --- */

    // change directory of shell
    if (chdir(dest_dir) != 0) {

        fprintf(stderr, "[!] cd: %s\n", strerror(errno));
        return EXIT_FAILURE;

    }

    
    return EXIT_SUCCESS;

}