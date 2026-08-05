#ifndef PROJECT_DIR_H
#define PROJECT_DIR_H

#include <libgen.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

char *get_project_dir(void);

#endif