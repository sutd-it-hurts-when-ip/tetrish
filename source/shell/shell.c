#include "builtins.h"
#include "shell.h"


/* ===== HELPER PROTOTYPES ===== */

static void get_cmd_path(char **cmd, char *cmd_path, size_t cmd_path_size);
static void tokenise(char *line, char **cmd);


/* ===== GLOBAL VARIABLES ===== */

// store shell directory
static char shell_dir[PATH_MAX];


/* ===== HELPERS ===== */

/**
 * Get full path of command from current working directory.
 */
static void get_cmd_path(char **cmd, char *cmd_path, size_t cmd_path_size) {

    // store command path length
    int l;


    /* ===== BUILD PATH ===== */

    // build path from shell directory
    l = snprintf(cmd_path, cmd_path_size, "%s" BIN_PATH "%s", shell_dir, cmd[0]);

    // check if path was truncated
    if (l < 0 || (size_t) l >= cmd_path_size) {

        fprintf(stderr, "[!] Command path too long.\n");
        _exit(126);

    }

}


/**
 * Split line into argument vector stored in cmd.
 */
static void tokenise(char *line, char **cmd) {

    // define char pointer to token (word) of command
    char *command_token;

    // initialise index to track number of parsed arguments
    int i = 0;


    /* ===== COMMAND TOKENISATION ===== */

    // parse first token (word) of command
    command_token = strtok(line, " \t\n");

    // continue parsing line into words and store in array
    while (command_token != NULL && i < MAX_ARGS - 1) {
        
        // duplicate token and store it
        cmd[i++] = strdup(command_token);

        // get next token
        command_token = strtok(NULL, " \t\n");

    }

    // reject command with too many arguments
    if (command_token != NULL) {

        fprintf(stderr, "[!] Exceeded maximum of %d arguments allowed.\n", MAX_ARGS - 1);

        // null-terminate cmd and free memory allocated to cmd
        cmd[i] = NULL;
        free_cmd(cmd);

        // discard command
        cmd[0] = NULL;

        return;

    }

    // null-terminate cmd array to mark end of arguments
    cmd[i] = NULL;

}


/* ===== SHELL FUNCTIONS ===== */

/**
 * Dispatch built-in else child process to run command.
 */
int dispatch(char **cmd) {

    // get built-in for cmd
    const builtin *b = get_builtin(cmd[0]);
    if (b != NULL) {

        return b->fn(cmd);

    }

    // default to running cmd in child process
    return fork_off(cmd);

}


/**
 * Tokenise and execute single line of shell input.
 */
int execute_line(const char *line) {

    // define char array to store command and arguments
    char *cmd[MAX_ARGS];

    // store deep copy of line
    char l[MAX_LINE];

    // store status of command
    int status;


    // create deep copy of line and store in l
    snprintf(l, sizeof(l), "%s", line);

    // split line into argument vector and store in cmd
    tokenise(l, cmd);

    // ignore empty command
    if (cmd[0] == NULL) {

        return EXIT_SUCCESS;

    }

    // run command as built-in or child process
    status = dispatch(cmd);


    free_cmd(cmd);

    return status;

}

/**
 * Fork off single child process.
 */
int fork_off(char **cmd) {

    // store process id
    pid_t pid;

    // store status of child process
    int status;


    /* ===== FORK OFF ===== */

    // fork off child process and get process id of process running
    pid = fork();

    // fork error handler
    if (pid < 0) {

        perror("[!] Failed to fork off child");
        return -1;

    }


    /* ===== CHILD PROCESS HANDLER ===== */

    if (pid == 0) {

        // get full path of command
        char cmd_path[PATH_MAX];
        get_cmd_path(cmd, cmd_path, sizeof(cmd_path));

        // attempt to execute command
        execv(cmd_path, cmd);

        // if execv returns, command execution failed
        switch (errno) {

            case ENOENT:

                fprintf(stderr, "[!] Command '%s' not found.\n", cmd[0]);
                _exit(127);

            case EACCES:
            case ENOEXEC:

                fprintf(stderr, "[!] Command '%s' not executable.\n", cmd[0]);
                _exit(126);

            default:

                perror("[!] execv failed");
                _exit(126);

        }
    
    }


    /* ===== PARENT PROCESS HANDLER ===== */

    // wait error handler
    if (waitpid(pid, &status, 0) < 0) {

        perror("[!] Failed to wait for child");
        return -1;

    }

    // child terminated normally
    if (WIFEXITED(status)) {

        return WEXITSTATUS(status);

    // child terminated by signal
    } else if (WIFSIGNALED(status)) {

        fprintf(stderr, "[!] Command '%s' terminated by signal %d.\n", cmd[0], WTERMSIG(status));
        return WTERMSIG(status) + 128;

    }

    return EXIT_SUCCESS;

}


/**
 * Free up memory allocated for cmd.
 */
void free_cmd(char **cmd) {

    for (int i = 0; cmd[i] != NULL; i++) {

        free(cmd[i]);

    }

}


/**
 * Getter method for shell_dir.
 */
const char *get_shell_dir(void) {

    return shell_dir;

}


/**
 * Store shell's directory on start-up in shell_dir.
 */
void init_shell_dir(void) {

    // get current working directory
    if (getcwd(shell_dir, sizeof(shell_dir)) == NULL) {

        perror("[!] Failed to get shell start-up directory");
        exit(EXIT_FAILURE);

    }

}


/**
 * Extract command from user input.
 */
int read_command(char **cmd) {

    // initialize count to track number of chars read
    int count = 0;

    // define char array to store command line input
    char line[MAX_LINE];


    /* ===== CHAR LOOP ===== */

    // infinite loop to read chars until newline, EOF, or maximum line length reached
    for (;;) {

        // read single char from stdin
        int current_char = fgetc(stdin);

        // break loop if EOF char
        if (current_char == EOF) {

            // signal EOF to caller if nothing read
            if (count == 0) {

                cmd[0] = NULL;
                return -1;

            }

            break;

        }

        // break loop if newline char
        if (current_char == '\n') {

            break;

        }

        // print error and exit if command exceeds maximum length
        if (count >= MAX_LINE - 1) {

            printf("[!] Command is too long, unable to process.\n");
            exit(EXIT_FAILURE);

        }

        // store char in line array and increment count
        line[count++] = (char) current_char;

    }


    // null-terminate command line string
    line[count] = '\0';

    // split line into argument vector and store in cmd
    tokenise(line, cmd);


    return EXIT_SUCCESS;

}


/**
 * Display shell prompt.
 */
void type_prompt(void) {

    // store current working directory
    char cwd[PATH_MAX];

    // print shell prompt
    getcwd(cwd, sizeof(cwd));
    printf("%s> ", cwd);

    // flush standard output buffer
    fflush(stdout);
    
}
