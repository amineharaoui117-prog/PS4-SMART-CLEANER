/*
 * PS4 SMART CLEANER - native read-only storage audit
 * This build inventories only explicitly allow-listed, accessible paths.
 * It NEVER unlinks, renames, truncates, or writes user files.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "../branding.h"

#define MAX_DEPTH 8
#define MAX_FILES 100000
#define MAX_LARGEST 10

typedef struct { unsigned long long size; char path[512]; } FileEntry;
static unsigned long long file_count, total_bytes, skipped_count;
static FileEntry largest[MAX_LARGEST];
static int largest_count;

typedef struct { char extension[16]; unsigned long long files, bytes; } TypeStat;
static TypeStat type_stats[12];
static int type_count;

static void record_type(const char *path, unsigned long long size) {
    const char *base = strrchr(path, '/');
    const char *dot = strrchr(base ? base + 1 : path, '.');
    char ext[16] = "no-extension";
    if (dot && dot[1]) {
        size_t n = strlen(dot + 1);
        if (n > sizeof(ext) - 1) n = sizeof(ext) - 1;
        for (size_t i = 0; i < n; ++i) {
            char c = dot[1 + i];
            ext[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
        }
        ext[n] = '\\0';
    }
    for (int i = 0; i < type_count; ++i) {
        if (strcmp(type_stats[i].extension, ext) == 0) {
            ++type_stats[i].files;
            type_stats[i].bytes += size;
            return;
        }
    }
    if (type_count < 12) {
        snprintf(type_stats[type_count].extension,
                 sizeof(type_stats[type_count].extension), "%s", ext);
        type_stats[type_count].files = 1;
        type_stats[type_count].bytes = size;
        ++type_count;
    } else {
        for (int i = 0; i < type_count; ++i) {
            if (strcmp(type_stats[i].extension, "other") == 0) {
                ++type_stats[i].files;
                type_stats[i].bytes += size;
                return;
            }
        }
        snprintf(type_stats[type_count - 1].extension,
                 sizeof(type_stats[type_count - 1].extension), "other");
        ++type_stats[type_count - 1].files;
        type_stats[type_count - 1].bytes += size;
    }
}

static int is_protected_name(const char *name) {
    /* Never descend into known system/game/save-related directory names. */
    static const char *blocked[] = {
        "system", "user", "app", "savedata", "save_data",
        "GoldHEN", "goldhen", "addcont", "patch", "trophy",
        "sce_sys", NULL
    };
    for (int i = 0; blocked[i]; ++i)
        if (strcmp(name, blocked[i]) == 0) return 1;
    return 0;
}
static void remember_file(unsigned long long size, const char *path) {
    int pos = largest_count;
    if (pos == MAX_LARGEST && size <= largest[pos-1].size) return;
    if (pos == MAX_LARGEST) --pos;
    else ++largest_count;
    while (pos > 0 && largest[pos-1].size < size) {
        largest[pos] = largest[pos-1]; --pos;
    }
    largest[pos].size = size;
    snprintf(largest[pos].path, sizeof(largest[pos].path), "%s", path);
}
static void scan_dir(const char *path, int depth) {
    if (depth > MAX_DEPTH || file_count >= MAX_FILES) { ++skipped_count; return; }
    DIR *dir = opendir(path);
    if (!dir) { ++skipped_count; return; }
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && file_count < MAX_FILES) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (is_protected_name(entry->d_name)) { ++skipped_count; continue; }
        char child[1024];
        int n = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(child)) { ++skipped_count; continue; }
        struct stat st;
        if (lstat(child, &st) != 0 || S_ISLNK(st.st_mode)) { ++skipped_count; continue; }
        if (S_ISDIR(st.st_mode)) scan_dir(child, depth + 1);
        else if (S_ISREG(st.st_mode)) {
            unsigned long long size = (unsigned long long)st.st_size;
            ++file_count; total_bytes += size; remember_file(size, child); record_type(child, size);
        }
    }
    closedir(dir);
}
static void report_filesystem(const char *path) {
    struct statvfs v;
    if (statvfs(path, &v) == 0) {
        unsigned long long total = (unsigned long long)v.f_blocks * v.f_frsize;
        unsigned long long freeb = (unsigned long long)v.f_bavail * v.f_frsize;
        printf("Storage mount: %s\nTotal: %llu MB | Available: %llu MB\n",
               path, total / 1048576ULL, freeb / 1048576ULL);
    } else printf("Storage mount unavailable: %s (errno %d)\n", path, errno);
}
int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("\n====================================\n");
    printf("       PS4 SMART CLEANER\n");
    printf("       READ-ONLY AUDIT MODE\n");
    printf("====================================\n");
    printf("Developer: %s | %s\n", APP_DEVELOPER_NAME, APP_DEVELOPER_PHONE);
    printf("Firmware target: PS4 9.00 / GoldHEN (not yet device-verified)\n\n");
    report_filesystem("/");
    /* Only scan the app sandbox. No broad scan of system, game, or save mounts. */
    if (access("/mnt/sandbox", R_OK | X_OK) == 0) {
        printf("\nScanning accessible application sandbox...\n");
        scan_dir("/mnt/sandbox", 0);
    } else printf("\nApplication sandbox is not accessible to this process.\n");
    printf("\nAudit summary\nFiles inspected: %llu\nData size: %llu MB\n",
           file_count, total_bytes / 1048576ULL);
    printf("Skipped/inaccessible/protected entries: %llu\n", skipped_count);
    printf("\nFile type summary (up to 12 groups):\n");
    for (int i = 0; i < type_count; ++i)
        printf(".%s | %llu files | %llu MB\n", type_stats[i].extension,
               type_stats[i].files, type_stats[i].bytes / 1048576ULL);
    printf("\nLargest accessible files:\n");
    for (int i = 0; i < largest_count; ++i)
        printf("%llu KB | %s\n", largest[i].size / 1024ULL, largest[i].path);
    printf("\nSAFETY: No files were deleted or modified.\n");
    printf("This audit does not claim to clean the full PS4 internal HDD.\n");
    return 0;
}
