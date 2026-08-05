#include <ctype.h>
#include <string.h>

#include "libs/rc_parser.h"


rc_line_type_t classify_rc_line(const char *line, const char **value) {

    /* --- SETUP --- */
    
    // copy pointer to line
    const char *p = line;

    // ignore leading whitespace
    while (isspace((unsigned char) *p)) {

        p++;

    }


    /* --- CLASSIFICATION --- */

    // handle empty line
    if (*p == '\0') {

        *value = NULL;
        return RC_LINE_EMPTY;

    }

    // handle path line
    if (strncmp(p, "PATH=", 5) == 0) {

        *value = p + 5;
        return RC_LINE_PATH;

    }

    // default to command line
    *value = p;
    return RC_LINE_COMMAND;

}
