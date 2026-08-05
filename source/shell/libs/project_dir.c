#include "libs/project_dir.h"


/* ===== GLOBAL VARIABLES ===== */

// store project directory
static char project_dir[PATH_MAX] = "";


/* ===== FUNCTIONS ===== */

/**
 * Get project directory. Returns the file path if found else NULL.
 */
char *get_project_dir(void) {

    // temporary buffer for path
    char path[PATH_MAX];


    // check for project directory already stored
    if (project_dir[0] != '\0') {

        return project_dir;

    }

    // get project directory from symbolic link pointing to executable file
    ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (n == -1) {

        return NULL;

    }
    path[n] = '\0';

    // get directory path from executable path
    char *dir = dirname(path);

    // go back from bin directory to project directory
    dir = (strcmp(basename(dir), "bin") == 0) ? dirname(dir) : dir;

    // store project directory
    snprintf(project_dir, sizeof(project_dir), "%s", dir);


    return project_dir;

}