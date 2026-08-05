#include "libs/miniz.h"
#include "libs/project_dir.h"
#include "system_program.h"


/* ===== GLOBAL VARIABLES ===== */

// store backup directory path
static char backup_path[PATH_MAX];


/* ===== HELPER PROTOTYPES ===== */

static bool add_dir_to_zip(mz_zip_archive *zip, const char *file_path, const char *archive_path);
static int resolve_backup_path(void);
static void zip_backup(bool is_dir);


/* ===== HELPERS ===== */

/**
 * Recursively add all files in directory to zip file. Returns true on success, false on failure.
 */
static bool add_dir_to_zip(mz_zip_archive *zip, const char *file_path, const char *archive_path) {

    // initialise directory stream
    DIR *d = opendir(file_path);
    if (d == NULL) {

        perror("[!] backup");
        return false;

    }

    // store directory entry
    struct dirent *entry;

    // store child disk path and archive path
    char entry_file_path[PATH_MAX];
    char entry_archive_path[PATH_MAX];

    // store file metadata
    struct stat st;


    // walk through all files in directory
    while ((entry = readdir(d)) != NULL) {

        // ignore parent and grandparent
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {

            continue;

        }

        // build entry disk path and archive path
        snprintf(entry_file_path, sizeof(entry_file_path), "%s/%s", file_path, entry->d_name);
        snprintf(entry_archive_path, sizeof(entry_archive_path), "%s/%s", archive_path, entry->d_name);

        // get entry metadata
        if (stat(entry_file_path, &st) == -1) {

            perror("[!] backup");
            continue;

        }

        // recursive call into sub-directory
        if (S_ISDIR(st.st_mode)) {

            if (!add_dir_to_zip(zip, entry_file_path, entry_archive_path)) {

                closedir(d);
                return false;

            }

        // add file to archive
        } else if (S_ISREG(st.st_mode)) {

            printf("    adding: %s\n", entry_file_path);
            if (!mz_zip_writer_add_file(zip, entry_archive_path, entry_file_path, NULL, 0, MZ_BEST_COMPRESSION)) {

                fprintf(stderr, "[!] backup: failed to add '%s' to archive.\n", entry_file_path);
                closedir(d);
                return false;

            }

        }

    }


    closedir(d);

    return true;

}


/**
 * Resolve backup directory path from BACKUP_DIR environment variable. Returns 1 if path points to
 * directory, 0 if path points to file.
 */
static int resolve_backup_path(void) {

    // store backup directory
    char *backup_dir;

    // store backup directory file metadata
    struct stat st;


    /* ===== VALIDATE BACKUP DIRECTORY ===== */

    // get backup directory
    backup_dir = getenv("BACKUP_DIR");
    if (backup_dir == NULL) {

        fprintf(stderr, "[!] backup: BACKUP_DIR environment variable not set.\n");
        exit(EXIT_FAILURE);

    }

    // get absolute path of backup directory
    if (realpath(backup_dir, backup_path) == NULL) {

        fprintf(stderr, "[!] backup: invalid BACKUP_DIR '%s': %s\n", backup_dir, strerror(errno));
        exit(EXIT_FAILURE);

    }

    // get backup directory file metadata
    if (stat(backup_path, &st) == -1) {

        perror("[!] backup");
        exit(EXIT_FAILURE);

    }

    // points to directory
    if (S_ISDIR(st.st_mode)) {

        return 1;

    // points to file
    } else if (S_ISREG(st.st_mode)) {

        return 0;

    // points to something random
    } else {

        fprintf(stderr, "[!] backup: invalid BACKUP_DIR '%s'.\n", backup_dir);
        exit(EXIT_FAILURE);

    }

}


/**
 * Handle zipping backup directory.
 */
static void zip_backup(bool is_dir) {

    // store target filename
    char temp_target_name[PATH_MAX];
    char *target_name;

    // store current timestamp
    time_t now;
    struct tm tm_now;
    char timestamp_now[16];

    // store zip filename
    char zip_name[PATH_MAX];

    // store project directory
    char *project_dir;

    // store archive directory
    char archive_dir[PATH_MAX];

    // store output paths
    char temp_path[PATH_MAX];
    char output_path[PATH_MAX];

    // initialise zip archive
    mz_zip_archive zip_archive;
    memset(&zip_archive, 0, sizeof(zip_archive));


    /* ===== SPLIT BACKUP PATH ===== */

    // get target filename from path
    // apparently dirname and basename truncate the input paths so buffer needed
    snprintf(temp_target_name, sizeof(temp_target_name), "%s", backup_path);
    target_name = basename(temp_target_name);


    /* ===== TIMESTAMP ZIP FILENAME ===== */

    // get current local timestamp
    now = time(NULL);
    if (localtime_r(&now, &tm_now) == NULL) {

        fprintf(stderr, "[!] backup: failed to get current time.\n");
        exit(EXIT_FAILURE);

    }

    // build zip filename with timestamp
    strftime(timestamp_now, sizeof(timestamp_now), "%Y%m%d%H%M%S", &tm_now);
    snprintf(zip_name, sizeof(zip_name), "%s-%s.zip", target_name, timestamp_now);


    /* ===== BUILD ARCHIVE DIRECTORY ===== */

    // get project directory
    project_dir = get_project_dir();
    if (project_dir == NULL) {

        perror("[!] backup");
        exit(EXIT_FAILURE);

    }

    // build archive directory
    snprintf(archive_dir, sizeof(archive_dir), "%s/archive", project_dir);

    // ensure archive directory exists
    if (mkdir(archive_dir, 0755) != 0 && errno != EEXIST) {

        perror("[!] backup");
        exit(EXIT_FAILURE);

    }

    // store output paths
    int temp_path_len = snprintf(temp_path, sizeof(temp_path), "%s/.tmp_%s", archive_dir, zip_name);
    int output_path_len = snprintf(output_path, sizeof(output_path), "%s/%s", archive_dir, zip_name);

    if (temp_path_len < 0 || (size_t)temp_path_len >= sizeof(temp_path) ||
        output_path_len < 0 || (size_t)output_path_len >= sizeof(output_path)) {

        fprintf(stderr, "[!] backup: archive path too long.\n");
        exit(EXIT_FAILURE);

    }


    /* ===== ZIP HANDLER ===== */

    // create hidden zip file
    printf("Creating backup of '%s' at '%s'\n", backup_path, output_path);
    if (!mz_zip_writer_init_file(&zip_archive, temp_path, 0)) {

        fprintf(stderr, "[!] backup: failed to initialise zip writer.\n");
        exit(EXIT_FAILURE);

    }

    // backup directory
    if (is_dir) {

        if (!add_dir_to_zip(&zip_archive, backup_path, target_name)) {

            mz_zip_writer_end(&zip_archive);
            unlink(temp_path);
            exit(EXIT_FAILURE);

        }

    // backup single file
    } else {

        if (!mz_zip_writer_add_file(&zip_archive, target_name, backup_path, NULL, 0, MZ_BEST_COMPRESSION)) {

            fprintf(stderr, "[!] backup: failed to add '%s' to archive.\n", backup_path);
            mz_zip_writer_end(&zip_archive);
            unlink(temp_path);
            exit(EXIT_FAILURE);

        }

    }

    // finalise archive
    if (!mz_zip_writer_finalize_archive(&zip_archive)) {

        fprintf(stderr, "[!] backup: failed to finalise  zip archive.\n");
        mz_zip_writer_end(&zip_archive);
        unlink(temp_path);
        exit(EXIT_FAILURE);

    }
    mz_zip_writer_end(&zip_archive);

    // rename zip file to unhide
    if (rename(temp_path, output_path) == -1) {

        perror("[!] backup");
        unlink(temp_path);
        exit(EXIT_FAILURE);

    }

    printf("Backup created successfully.\n");

}


/* ===== MAIN FUNCTION ===== */

int main(int argc, char **args) {

    // remove unused parameter warning
    (void) argc;
    (void) args;


    // store whether backup directory path points to directory or file
    bool is_dir;


    // resolve and validate backup directory path
    is_dir = (bool) resolve_backup_path();

    // zip backup directory
    zip_backup(is_dir);

    
    return EXIT_SUCCESS;

}