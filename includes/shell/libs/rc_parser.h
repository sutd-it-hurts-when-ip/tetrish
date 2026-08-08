#ifndef RC_PARSER_H
#define RC_PARSER_H

#include <ctype.h>
#include <string.h>

typedef enum {
    RC_LINE_COMMAND,
    RC_LINE_EMPTY,
    RC_LINE_ENV
} rc_line_type_t;

rc_line_type_t classify_rc_line(const char *line, const char **value);

#endif