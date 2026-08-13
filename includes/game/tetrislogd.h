#ifndef TETRISLOGD_H
#define TETRISLOGD_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mqueue.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/poll.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <time.h>

#include "common/config.h"
#include "common/daemon.h"
#include "common/log_mq.h"
#include "common/log_record.h"
#include "common/project_dir.h"

#endif