#include "libs/project_dir.h"
#include "system_program.h"


/* ===== HELPER PROTOTYPES ===== */

static void spawn_daemon(void);
static int daemon_work(void);


/* ===== HELPERS ===== */

/**
 * Handles spawning daemon process. Only daemon process continues running main function.
 */
static void spawn_daemon(void) {

    // store process id
    pid_t pid;


    /* ===== FORK OFF ===== */

    // fork off child process and get process id of process running
    pid = fork();

    // fork error handler
    if (pid < 0) {

        perror("[!] dspawn");
        exit(EXIT_FAILURE);

    }


    /* ===== INTERMEDIATE CHILD PROCESS HANDLER ===== */

    if (pid == 0) {

        /* ===== SESSION LEADER ===== */

        // i am the captain now
        if (setsid() < 0) {

            exit(EXIT_FAILURE);

        }

        // signal to ignore hangup signal when commit sudoku later
        signal(SIGHUP, SIG_IGN);


        /* ===== FORK OFF AGAIN ===== */

        // fork off child process and get process id of process running
        pid = fork();

        // fork error handler
        if (pid < 0) {

            perror("[!] dspawn");
            exit(EXIT_FAILURE);

        }


        /* ===== DAEMON CHILD PROCESS HANDLER ===== */

        if (pid == 0) {

            // newly created files have all permissions set
            umask(0);

            // change working directory to root
            chdir("/");

            // close all file descriptors
            for (int fd = sysconf(_SC_OPEN_MAX); fd >= 0; fd--) {

                close(fd);
            
            }

            // attach file descriptors 0, 1, and 2 to /dev/null
            int null_fd = open("/dev/null", O_RDWR);
            if (null_fd != -1) {

                dup2(null_fd, STDIN_FILENO);
                dup2(null_fd, STDOUT_FILENO);
                dup2(null_fd, STDERR_FILENO);

                if (null_fd > 2) {

                    close(null_fd);

                }
                
            }


        /* ===== DAEMON PARENT PROCESS HANDLER ===== */

        } else {

            // orphan daemon child
            exit(EXIT_SUCCESS);
    
        }


    /* ===== INTERMEDIATE PARENT PROCESS HANDLER ===== */

    } else {

        // reap intermediate child
        waitpid(pid, NULL, 0);


        exit(EXIT_SUCCESS);

    }

}


/**
 * Handles daemon work loop. Writes basic information on the daemon before logging a line every 10
 * seconds for 10 iterations before despawning.
 */
static int daemon_work(void) {

    // store log file path
    char output_file_path[PATH_MAX];

    int num = 0;
    FILE *fptr;
    char *cwd;
    char buffer[1024];


    // build log path from project directory
    snprintf(output_file_path, sizeof(output_file_path), "%s/dspawn.log", get_project_dir());

    // get file pointer to log file in append mode
    fptr = fopen(output_file_path, "a");
    if (fptr == NULL) {

        return EXIT_FAILURE;

    }

    // write pid of daemon
    fprintf(fptr, "Daemon process running with PID: %d, PPID: %d, opening logfile with FD %d\n", getpid(), getppid(), fileno(fptr));

    // then write cwd
    cwd = getcwd(buffer, sizeof(buffer));
    if (cwd == NULL) {

        perror("getcwd() error");
        fclose(fptr);
        return EXIT_FAILURE;

    }
    fprintf(fptr, "Current working directory: %s\n", cwd);
    fclose(fptr);

    while (1) {

        fptr = fopen(output_file_path, "a");
        if (fptr == NULL) {

            return EXIT_FAILURE;

        }

        fprintf(fptr, "PID %d Daemon writing line %d to the file.  \n", getpid(), num);
        num++;

        fclose(fptr);

        sleep(10);

        // we just let this process terminate after 10 counts
        if (num == 10) {

            break;

        }

    }

    return EXIT_SUCCESS;

}


/* ===== MAIN FUNCTION ===== */

int main(int argc, char **args) {

    // remove unused parameter warning
    (void) argc;
    (void) args;
    

    // get project directory before forking off
    if (get_project_dir() == NULL) {

        perror("[!] dspawn");
        exit(EXIT_FAILURE);

    }

    // spawn orphan daemon child
    spawn_daemon();

    // send the daemon to work
    return daemon_work();

}