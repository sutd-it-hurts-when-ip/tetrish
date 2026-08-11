#include "common/daemon.h"


/* ===== GLOBAL VARIABLES ===== */

static int ready_fd = -1;
static int pidfile_fd = -1; 


/* ===== HELPER PROTOTYPES ===== */

static int wait_daemon_ready(const char *name, int read_fd, int timeout);
static int write_pidfile(const char *path);


/* ===== HELPERS ===== */

/**
 * Block until daemon sends ready status. Returns exit status for original process.
 */
static int wait_daemon_ready(const char *name, int read_fd, int timeout) {

    ssize_t n;
    struct pollfd pfd = { .fd = read_fd, .events = POLLIN, .revents = 0 };
    unsigned char status = 0;


    /* ===== WAIT ===== */

    // block until data to read or timeout
    // retry if interrupted by signal
    do {

        n = poll(&pfd, 1, timeout * 1000);

    } while (n == -1 && errno == EINTR);

    // handle poll error
    if (n == -1) {

        fprintf(stderr, "[!] %s: failed to await daemon spawn (%s)\n", name, strerror(errno));
        return EXIT_FAILURE;
        
    }

    // handle poll timeout
    if (n == 0) {

        fprintf(stderr, "[!] %s: timed out after %ds awaiting daemon spawn\n", name, timeout);
        return EXIT_FAILURE;

    }

    
    /* ===== READ STATUS ===== */

    // read status byte
    // retry if interrupted by signal
    do {

        n = read(read_fd, &status, 1);

    } while (n == -1 && errno == EINTR);

    // handle read error
    if (n == -1) {

        fprintf(stderr, "[!] %s: failed to read daemon status (%s)\n", name, strerror(errno));
        return EXIT_FAILURE;

    }

    // handle all write ends closed
    if (n == 0) {

        fprintf(stderr, "[!] %s: daemon died during spawning\n", name);
        return EXIT_FAILURE;

    }

    // daemon sent error status
    if (status != 0) {

        fprintf(stderr, "[!] %s: failed to start (%s)\n", name, strerror(status));
        return EXIT_FAILURE;

    }


    return EXIT_SUCCESS;

}


/**
 * Open and lock pidfile at path and write daemon pid to pidfile. Returns EXIT_SUCCESS on success
 * else -1.
 */
static int write_pidfile(const char *path) {

    int len;
    char pid[32];


    // open or create pidfile
    pidfile_fd = open(path, O_WRONLY | O_CREAT, 0644);
    if (pidfile_fd == -1) {

        return -1;

    }

    // place non-blocking exclusive lock on pidfile
    // prevents second instance of daemon
    if (flock(pidfile_fd, LOCK_EX | LOCK_NB) == -1) {

        close(pidfile_fd);
        pidfile_fd = -1;
        return -1;

    }

    // discard any pid left by previous run
    if (ftruncate(pidfile_fd, 0) == -1) {

        close(pidfile_fd);
        pidfile_fd = -1;
        return -1;

    }

    // get pid of current process
    len = snprintf(pid, sizeof(pid), "%d\n", (int) getpid());

    // write pid to pidfile
    if (len == -1 || write(pidfile_fd, pid, len) != len) {

        close(pidfile_fd);
        pidfile_fd = -1;
        return -1;

    }


    return EXIT_SUCCESS;

}


/* ===== FUNCTIONS ===== */

/**
 * Send daemon start-up status to original process.
 * 
 * Pass 0 once daemon is ready.
 */
void send_daemon_status(int code) {

    ssize_t n;
    unsigned char status;


    // ensure status fits a byte
    status = (unsigned char) (code < 0 || code > 255) ? EIO : code;

    // return early if no pipe to write to
    if (ready_fd == -1) {

        return;

    }

    // write daemon status to pipe
    // retry if interrupted by signal
    do {

        n = write(ready_fd, &status, 1);

    } while (n == -1 && errno == EINTR);

    // reset
    close(ready_fd);
    ready_fd = -1;

}


/**
 * Handles spawning daemon process. Only daemon process continues running. Updates pidfile to track
 * daemon and ensure single instance.
 * 
 * Caller must call send_daemon_status(0) to notify main program that daemon is ready.
 */
int spawn_daemon(const char *name, const char *work_dir, const char *pidfile, int timeout) {

    int ready_pipefd[2];
    pid_t pid;


    /* ===== READY PIPE ===== */

    // create pipe to notify caller when daemon ready
    if (pipe(ready_pipefd) == -1) {

        fprintf(stderr, "[!] %s: failed to create ready pipe (%s)\n", name, strerror(errno));
        return -1;

    }


    /* ===== FORK OFF ===== */

    // fork off child process and get process id of process running
    pid = fork();

    // fork error handler
    if (pid < 0) {

        fprintf(stderr, "[!] %s: failed to fork off child (%s)\n", name, strerror(errno));
        
        close(ready_pipefd[0]);
        close(ready_pipefd[1]);
        return -1;

    }


    /* ===== INTERMEDIATE PARENT PROCESS HANDLER ===== */

    if (pid > 0) {

        int status;


        // drop write end 
        // only daemon holds write end so read end sees EOF if daemon dies
        close(ready_pipefd[1]);

        // reap intermediate child
        waitpid(pid, NULL, 0);

        // get ready status of daemon
        status = wait_daemon_ready(name, ready_pipefd[0], timeout);

        close(ready_pipefd[0]);
        exit(status);


    /* ===== INTERMEDIATE CHILD PROCESS HANDLER ===== */

    } else {

        // drop read end
        close(ready_pipefd[0]);


        /* ===== SESSION LEADER ===== */

        // i am the captain now
        if (setsid() < 0) {

            _exit(EXIT_FAILURE);

        }

        // signal to ignore hangup signal while setting up
        signal(SIGHUP, SIG_IGN);


        /* ===== FORK OFF AGAIN ===== */

        // fork off child process and get process id of process running
        pid = fork();

        // fork error handler
        if (pid < 0) {

            _exit(EXIT_FAILURE);

        }


        /* ===== DAEMON PARENT PROCESS HANDLER ===== */

        if (pid > 0) {

            // orphan daemon child
            _exit(EXIT_SUCCESS);


        /* ===== DAEMON CHILD PROCESS HANDLER ===== */
    
        } else {

            // store write end
            ready_fd = ready_pipefd[1];

            // newly created files have all permissions set
            umask(0);

            // change working directory
            if (chdir(work_dir) == -1) {

                send_daemon_status(errno);
                _exit(EXIT_FAILURE);

            }


            /* ===== FILE DESCRIPTORS ===== */

            // close all file descriptors except ready_fd
            for (int fd = sysconf(_SC_OPEN_MAX); fd >= 0; fd--) {

                if (fd != ready_fd) {
                    
                    close(fd);

                }
            
            }

            // detach from terminal
            int null_fd = open("/dev/null", O_RDWR);
            if (null_fd == -1) {

                send_daemon_status(errno);
                _exit(EXIT_FAILURE);

            }

            // attach file descriptors 0, 1, and 2 to '/dev/null'
            if (dup2(null_fd, STDIN_FILENO) == -1 || dup2(null_fd, STDOUT_FILENO) == -1 ||
                dup2(null_fd, STDERR_FILENO) == -1) {

                send_daemon_status(errno);
                close(null_fd);
                _exit(EXIT_FAILURE);

            }

            if (null_fd > 2) {

                close(null_fd);

            }


            /* ===== PIDFILE ===== */

            // update pidfile to track daemon and ensure single instance
            if (write_pidfile(pidfile) == -1) {

                send_daemon_status(errno);
                _exit(EXIT_FAILURE);

            }


            // signal to unignore hangup signal for reloading
            signal(SIGHUP, SIG_DFL);


            return 0;

        }

    }

}