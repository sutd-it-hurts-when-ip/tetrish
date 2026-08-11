#include "libs/rc_parser.h"


/**
 * Classify one line from .tetrishrc file.
 * 
 * On RC_LINE_COMMAND, *value points to trimmed command text.
 * On RC_LINE_EMPTY, *value set to NULL.
 * On RC_LINE_ENV, *value points to '=' of 'KEY=VALUE'.
 * 
 * The returned pointer is into the input buffer. Do not free it. Do not modify the contents of the 
 * input string.
 *
 * A line that starts with 'PATH' but does NOT contain '=' immediately after (for example 
 * 'PATHETIC') is RC_LINE_COMMAND, not RC_LINE_ENV.
 */
rc_line_type_t classify_rc_line(const char *line, const char **value) {

    const char *p;


    /* ===== SETUP ===== */
    
    // copy pointer to line
    p = line;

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
    if ((*value = strchr(p, '=')) != NULL) {
        
        return RC_LINE_ENV;

    }

    // default to command line
    *value = p;
    return RC_LINE_COMMAND;

}
