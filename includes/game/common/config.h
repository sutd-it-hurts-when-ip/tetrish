#ifndef CONFIG_H
#define CONFIG_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char ca_path[PATH_MAX];
    char cert_path[PATH_MAX];
    char key_path[PATH_MAX];
    uint16_t listen_port;
    char log_ipc[PATH_MAX];
    char log_path[PATH_MAX];
} config_t;

void load_config(config_t *config);

#endif