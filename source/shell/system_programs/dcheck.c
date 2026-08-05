#include "system_program.h"


/* ===== MAIN FUNCTION ===== */

int main(int argc, char **args) {

    // remove unused parameter warning
    (void) argc;
    (void) args;


    // initialise daemon count
    int dcount = 0;

    // store file path to pipe
    FILE *fp;

    // temporary line buffer
    char line[1024];


    // re-direct output to be read
    fp = popen("ps -efj | grep dspawn  | grep -Ev 'tty|pts'", "r");
    if (fp == NULL) {

        perror("[!] dcheck");
        return EXIT_FAILURE;

    }

    // count output lines
    while (fgets(line, sizeof(line), fp) != NULL) {

        dcount++;

    }

    // close pipe
    int status = pclose(fp);
    if (status == -1) {

        perror("[!] dheck");
        return EXIT_FAILURE;

    }


    printf("Live daemons: %d\n", dcount);

    return EXIT_SUCCESS;

}