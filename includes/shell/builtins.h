#ifndef BUILTINS_H
#define BUILTINS_H

#include "shell.h"

#define BUILTIN_EXIT_SHELL (-67)

typedef int (*builtin_fn)(char **cmd);

typedef struct {
    const char *name;
    const char *desc;
    const char *usage;
    builtin_fn fn;
} builtin;

const builtin *get_builtin(const char *name);
const builtin *get_builtins(void);
size_t get_builtins_count(void);

int builtin_cd(char **cmd);
int builtin_env(char **cmd);
int builtin_exit(char **cmd);
int builtin_help(char **cmd);
int builtin_setenv(char** cmd);
int builtin_tetris_up(char **cmd);
int builtin_unsetenv(char **cmd);
int builtin_usage(char **cmd);

#endif