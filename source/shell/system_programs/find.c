#include "system_program.h"


/**
 * List all files matching the name in args[1] under current directory and sub-directories.
 */
int execute(char **args) {

    if (args[1] == NULL) {

        printf("Usage: find [keyword], to find any matching filename in this directory or its children\n");
        return 1;

    }

    char *dir_name = args[0];
    char *to_match = args[1];
    char local_dir_name[SHELL_BUFFERSIZE];

    // open the directory specified by "dir_name"
    DIR *d;
    if (strcmp(dir_name, "find") == 0) {

        d = opendir(".");
        // getcwd(local_dir_name, SHELL_BUFFERSIZE);
        sprintf(local_dir_name, ".");
        dir_name = local_dir_name;
        
    } else {

        d = opendir(dir_name);

    }

    // check it was opened
    if (!d) {

        fprintf(stderr, "Cannot open directory '%s': %s\n", dir_name, strerror(errno));
        return 1;

    }

    while (1) {

        struct dirent *entry;
        const char *d_name;

        // readdir gets subsequent entries from d
        entry = readdir(d);
        if (!entry) {

            // no more entries in directory so break out of while loop
            break;

        }
        d_name = entry->d_name;

        // print name of file and directory if matches keyword
        if (strstr(d_name, to_match) != NULL) {

            printf("%s/%s\n", dir_name, d_name);

        }

        if (entry->d_type & DT_DIR) {

            // check that directory is not d or d's parent
            if (strcmp(d_name, "..") != 0 && strcmp(d_name, ".") != 0) {

                int path_length;
                char path[PATH_MAX];

                path_length = snprintf(path, 1024, "%s/%s", dir_name, d_name);

                if (path_length >= PATH_MAX) {

                    fprintf(stderr, "Path length has got too long.\n");
                    exit(EXIT_FAILURE);

                }

                // recursively call list_dir with the new path.
                args[0] = path;
                execute(args);
                
            }

        }

    }

    // close directory after going through all entries
    if (closedir(d)) {

        fprintf(stderr, "Could not close '%s': %s\n", dir_name, strerror(errno));

    }

    
    return EXIT_SUCCESS;
    
}


int main(int argc, char **args) {

    // remove unused parameter warning
    (void) argc;


    return execute(args);

}