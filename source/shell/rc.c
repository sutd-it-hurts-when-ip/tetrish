#include "libs/rc_parser.h"
#include "shell.h"


void run_rc(void) {

    // store line read
    char line[MAX_LINE];

    // store rc
    FILE *rc;

    // store rc file path
    char rc_path[PATH_MAX];


    /* ===== OPEN FILE ===== */

    // get full path of rc and store in rc_path
    snprintf(rc_path, sizeof(rc_path), "%s/.tetrishrc", get_shell_dir());

    // open rc in read mode
    rc = fopen(rc_path, "r");

    // return early if no rc found
    if (rc == NULL) {

        return;

    }


    /* ===== LINE LOOP ===== */

    // loop through each line in rc
    while (fgets(line, sizeof(line), rc) != NULL) {

        // store command or 'PATH=' value
        const char *value;

        // remove trailing new-line character
        line[strcspn(line, "\n")] = '\0';

        // handle line classifications
        switch (classify_rc_line(line, &value)) {

            case RC_LINE_COMMAND:

                execute_line(line);
                break;
            
            case RC_LINE_EMPTY:

                break;

            case RC_LINE_PATH:

                // set PATH environment variable
                setenv("PATH", value, 1);
                break;

        }

    }

    
    fclose(rc);

}