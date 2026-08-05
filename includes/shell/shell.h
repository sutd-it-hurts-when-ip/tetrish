#ifndef SHELL_H
#define SHELL_H

#include <errno.h>
#include <limits.h> // for PATH_MAX
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define BIN_PATH "/bin/"
#define MAX_ARGS 64
#define MAX_LINE 1024

const char *get_shell_dir(void);

int dispatch(char **cmd);
int execute_line(const char *line);
int fork_off(char **cmd);
void free_cmd(char **cmd);
void init_shell_dir(void);
int read_command(char **cmd);
void type_prompt(void);

#endif