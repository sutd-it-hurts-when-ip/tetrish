#ifdef __linux__
#include <sys/sysinfo.h>
#endif

#include "system_program.h"


#define SYS_LINE_LENGTH 256

// store sys information lines
typedef struct {
    char cpu[SYS_LINE_LENGTH];
    char host[SYS_LINE_LENGTH];
    char kernel[SYS_LINE_LENGTH];
    char mem_total[SYS_LINE_LENGTH];
    char os[SYS_LINE_LENGTH];
    char uptime[SYS_LINE_LENGTH];
    char user[SYS_LINE_LENGTH];
} sys_lines;


/* ===== HELPER PROTOTYPES ===== */

void format_uptime(long uptime, char *output, int output_size);
void get_cpu_info(sys_lines *lines);
void get_os_info(sys_lines *lines);
void get_sys_info(sys_lines *lines);
void get_user_info(sys_lines *lines);


/* ===== HELPERS ===== */

/**
 * Format input uptime in seconds into days, hours, and minutes stored in output.
 */
void format_uptime(long uptime, char *output, int output_size) {

    // store days, hours, and minutes
    int days;
    int hours;
    int mins;


    /* ===== SPLIT UPTIME ===== */

    // compute days, hours, and minutes
    days = uptime / 86400;
    hours = (uptime % 86400) / 3600;
    mins = (uptime % 3600) / 60;


    /* ===== FORMAT UPTIME ===== */

    // update output
    snprintf(output, output_size, "%d days, %d hours, %d minutes", days, hours, mins);

}


/**
 * Get CPU and store in sys_lines object.
 */
void get_cpu_info(sys_lines *lines) {

    // store cpu info file path
    FILE *fp;

    // store read line
    char read_line[256];
    

    // open cpuinfo file in read mode
    fp = fopen("/proc/cpuinfo", "r");
    if (!fp) {

        perror("[!] sys");
        return;

    }

    // read lines until model name found
    while (fgets(read_line, sizeof(read_line), fp)) {

        if (strncmp(read_line, "model name", 10) == 0) {

            // get pointer to colon char
            char *colon_ptr = strchr(read_line, ':');
            if (colon_ptr) {

                // update sys_lines
                snprintf(lines->cpu, sizeof(lines->cpu), "%s", colon_ptr + 2);

                // strip trailing new-line char
                lines->cpu[strcspn(lines->cpu, "\n")] = '\0';

            }

        break;

        }

    }


    fclose(fp);

}


/**
 * Get host, kernel, and OS and store in sys_lines object.
 */
void get_os_info(sys_lines *lines) {

    // store utsname object
    struct utsname os_info;


    // get utsname object
    if (uname(&os_info) != 0) {

        perror("[!] sys");
        return;

    }

    // update sys_lines
    snprintf(lines->host, sizeof(lines->host), "%s", os_info.nodename);
    snprintf(lines->kernel, sizeof(lines->kernel), "%s", os_info.release);
    snprintf(lines->os, sizeof(lines->os), "%s", os_info.sysname);

}


/**
 * Get total memory and uptime (time since boot) in seconds and store in sys_lines object. Only
 * supports Linux (including WSL).
 */
void get_sys_info(sys_lines *lines) {

#ifdef __linux__

    // store sysinfo object
    struct sysinfo si;


    // get sysinfo object
    if (sysinfo(&si) != 0) {

        perror("[!] sys");
        return;

    }

    // format and update sys_lines
    format_uptime(si.uptime, lines->uptime, sizeof(lines->uptime));
    snprintf(lines->mem_total, sizeof(lines->mem_total), "%ld", si.totalram * si.mem_unit / 1024);

#else

    // cringe detected
    return;

#endif

}


/**
 * Get user and store in sys_lines.
 */
void get_user_info(sys_lines *lines) {

    // store passwd object
    struct passwd *pw;


    // get passwd object
    pw = getpwuid(getuid());

    // update sys_lines
    snprintf(lines->user, sizeof(lines->user), "%s", pw->pw_name);

}


/**
 * Print sys_lines.
 */
void print_sys_lines(sys_lines *lines) {

    // store pointer to label and value of each line to be displayed
    typedef struct {
        const char *label;
        const char *value;
    } display_line;


    // initialise display lines
    display_line display_lines[] = {
        { "OS", lines->os },
        { "Kernel", lines->kernel },
        { "Host", lines->host },
        { "Uptime", lines->uptime },
        { "User", lines->user },
        { "CPU", lines->cpu },
        { "Total Memory", lines->mem_total }
    };

    // print each display line
    printf("\n");
    for (size_t i = 0; i < sizeof(display_lines) / sizeof(display_line); i++) {

        // cringe handler
        const char *value = display_lines[i].value;
        if (value[0] == '\0') {

            value = "unknown";

        }

        printf("%-12s   %s\n", display_lines[i].label, value);

    }
    printf("\n");

}


/* ===== MAIN FUNCTION ===== */

int main(int argc, char **args) {

    // remove unused parameter warning
    (void) argc;
    (void) args;
    

    // store sys_lines object
    sys_lines lines;


    /* ===== GET INFORMATION ===== */

    // get cpu
    get_cpu_info(&lines);

    // get host, kernel, and os
    get_os_info(&lines);

    // get total memory and uptime (only for linux)
    get_sys_info(&lines);

    // get user
    get_user_info(&lines);


    /* ===== DISPLAY INFORMATION ===== */

    print_sys_lines(&lines);


    return EXIT_SUCCESS;

}