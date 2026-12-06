/*
 * PS4 SMART CLEANER - safe private-cache cleaner and storage audit
 * This build cleans only its own dedicated /data cache directory, then audits
 * explicitly allow-listed paths. It never touches system/game/save/GoldHEN data.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <orbis/MsgDialog.h>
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
        ext[n] = '\0';
    }
    for (int i = 0; i < type_count; ++i) {
        if (strcmp(type_stats[i].extension, ext) == 0) {
            ++type_stats[i].files; type_stats[i].bytes += size; return;
        }
    }
    if (type_count < 12) {
        snprintf(type_stats[type_count].extension, sizeof(type_stats[type_count].extension), "%s", ext);
        type_stats[type_count].files = 1; type_stats[type_count].bytes = size; ++type_count;
    } else {
        for (int i = 0; i < type_count; ++i) if (strcmp(type_stats[i].extension, "other") == 0) {
            ++type_stats[i].files; type_stats[i].bytes += size; return;
        }
        snprintf(type_stats[type_count - 1].extension, sizeof(type_stats[type_count - 1].extension), "other");
        ++type_stats[type_count - 1].files; type_stats[type_count - 1].bytes += size;
    }
}
static int is_protected_name(const char *name) {
    static const char *blocked[] = {"system","user","app","savedata","save_data","GoldHEN","goldhen","addcont","patch","trophy","sce_sys",NULL};
    for (int i = 0; blocked[i]; ++i) if (strcmp(name, blocked[i]) == 0) return 1;
    return 0;
}
static void remember_file(unsigned long long size, const char *path) {
    int pos = largest_count;
    if (pos == MAX_LARGEST && size <= largest[pos-1].size) return;
    if (pos == MAX_LARGEST) --pos; else ++largest_count;
    while (pos > 0 && largest[pos-1].size < size) { largest[pos] = largest[pos-1]; --pos; }
    largest[pos].size = size; snprintf(largest[pos].path, sizeof(largest[pos].path), "%s", path);
}
static void scan_dir(const char *path, int depth) {
    if (depth > MAX_DEPTH || file_count >= MAX_FILES) { ++skipped_count; return; }
    DIR *dir = opendir(path); if (!dir) { ++skipped_count; return; }
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && file_count < MAX_FILES) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (is_protected_name(entry->d_name)) { ++skipped_count; continue; }
        char child[1024]; int n = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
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
#define OWN_CACHE_PARENT "/data/PS4-SMART-CLEANER"
#define OWN_CACHE_PATH "/data/PS4-SMART-CLEANER/cache"
#define CLEAN_MAX_DEPTH 6
#define CLEAN_MAX_FILES 10000
static unsigned long long cleaned_bytes, cleaned_files, clean_skipped;
static int ensure_owned_cache(void) {
    struct stat st;
    if (lstat("/data", &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return 0;
    if (mkdir(OWN_CACHE_PARENT, 0700) != 0 && errno != EEXIST) return 0;
    if (lstat(OWN_CACHE_PARENT, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return 0;
    if (mkdir(OWN_CACHE_PATH, 0700) != 0 && errno != EEXIST) return 0;
    if (lstat(OWN_CACHE_PATH, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return 0;
    return 1;
}
static void clean_owned_cache_dir(const char *path, int depth) {
    if (depth > CLEAN_MAX_DEPTH || cleaned_files >= CLEAN_MAX_FILES) { ++clean_skipped; return; }
    DIR *dir = opendir(path); if (!dir) { ++clean_skipped; return; }
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && cleaned_files < CLEAN_MAX_FILES) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char child[1024]; int n = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(child)) { ++clean_skipped; continue; }
        struct stat st;
        if (lstat(child, &st) != 0 || S_ISLNK(st.st_mode)) { ++clean_skipped; continue; }
        if (S_ISDIR(st.st_mode)) { clean_owned_cache_dir(child, depth + 1); if (rmdir(child) != 0) ++clean_skipped; }
        else if (S_ISREG(st.st_mode)) {
            unsigned long long size = (unsigned long long)st.st_size;
            if (unlink(child) == 0) { cleaned_bytes += size; ++cleaned_files; } else ++clean_skipped;
        } else ++clean_skipped;
    }
    closedir(dir);
}
static void clean_private_cache(void) {
    if (!ensure_owned_cache()) { printf("Private cache unavailable; no files changed.\n"); return; }
    clean_owned_cache_dir(OWN_CACHE_PATH, 0);
    printf("Private app cache cleaned: %llu files, %llu KB released.\n", cleaned_files, cleaned_bytes / 1024ULL);
    printf("Skipped entries: %llu. Scope: %s only.\n", clean_skipped, OWN_CACHE_PATH);
}
static void report_filesystem(const char *path) {
    struct statvfs v;
    if (statvfs(path, &v) == 0) {
        unsigned long long total = (unsigned long long)v.f_blocks * v.f_frsize;
        unsigned long long freeb = (unsigned long long)v.f_bavail * v.f_frsize;
        unsigned long long used = total > freeb ? total - freeb : 0;
        unsigned long long used_pct = total ? (used * 100ULL) / total : 0;
        printf("[OK] Mount readable: %s\n", path);
        printf("     Capacity: %llu MB | Used: %llu MB (%llu%%) | Available: %llu MB%s\n",
               total / 1048576ULL, used / 1048576ULL, used_pct, freeb / 1048576ULL,
               (v.f_flag & ST_RDONLY) ? " | READ-ONLY" : "");
    } else printf("[SKIP] Mount unavailable: %s (errno %d)\n", path, errno);
}
static void audit_storage_mounts(void) {
    static const char *mounts[] = {"/","/data","/user","/mnt/sandbox","/mnt/usb0","/mnt/usb1",NULL};
    printf("\nRead-only storage and filesystem check\n");
    printf("This checks mount access and free-space metadata only; it is not a SMART/bad-sector test.\n");
    for (int i = 0; mounts[i]; ++i) report_filesystem(mounts[i]);
}
/* Native PS4 developer-information dialog, separate from the audit output. */
static void show_developer_window(void) {
    OrbisMsgDialogParam param;
    OrbisMsgDialogUserMessageParam user;
    OrbisMsgDialogResult result;
    char message[256];
    memset(&param, 0, sizeof(param));
    memset(&user, 0, sizeof(user));
    memset(&result, 0, sizeof(result));
    snprintf(message, sizeof(message),
             "PS4 SMART CLEANER\n\nDeveloper: %s\nContact: %s\n\nSafe private cache cleaner",
             APP_DEVELOPER_NAME, APP_DEVELOPER_PHONE);
    user.buttonType = ORBIS_MSG_DIALOG_BUTTON_TYPE_OK;
    user.msg = message;
    param.baseParam.size = sizeof(param);
    param.baseParam.magic = ORBIS_COMMON_DIALOG_MAGIC_NUMBER;
    param.size = sizeof(param);
    param.mode = ORBIS_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &user;
    if (sceMsgDialogInitialize() != 0) return;
    if (sceMsgDialogOpen(&param) == 0) {
        while (sceMsgDialogGetStatus() == ORBIS_COMMON_DIALOG_STATUS_RUNNING) {
            sceMsgDialogUpdateStatus();
            usleep(100000);
        }
        sceMsgDialogGetResult(&result);
        sceMsgDialogClose();
    }
    sceMsgDialogTerminate();
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    show_developer_window();
    printf("\n====================================\n");
    printf("       PS4 SMART CLEANER\n");
    printf("       SAFE PRIVATE CACHE CLEANER\n");
    printf("====================================\n");
    printf("DEVELOPER / CONTACT\n");
    printf("------------------------------\n");
    printf("Name : %s\n", APP_DEVELOPER_NAME);
    printf("Phone: %s\n", APP_DEVELOPER_PHONE);
    printf("------------------------------\n");
    printf("Firmware target: PS4 9.00 / GoldHEN (not yet device-verified)\n\n");
    clean_private_cache();
    audit_storage_mounts();
    if (access("/mnt/sandbox", R_OK | X_OK) == 0) {
        printf("\nScanning accessible application sandbox...\n"); scan_dir("/mnt/sandbox", 0);
    } else printf("\nApplication sandbox is not accessible to this process.\n");
    printf("\nAudit summary\nFiles inspected: %llu\nData size: %llu MB\n", file_count, total_bytes / 1048576ULL);
    printf("Skipped/inaccessible/protected entries: %llu\n", skipped_count);
    printf("\nFile type summary (up to 12 groups):\n");
    for (int i = 0; i < type_count; ++i)
        printf(".%s | %llu files | %llu MB\n", type_stats[i].extension, type_stats[i].files, type_stats[i].bytes / 1048576ULL);
    printf("\nLargest accessible files:\n");
    for (int i = 0; i < largest_count; ++i) printf("%llu KB | %s\n", largest[i].size / 1024ULL, largest[i].path);
    printf("\nSAFETY: Only the dedicated app cache was cleaned.\n");
    printf("System/game cache and disk repair are not attempted; protected data remains untouched.\n");
    return 0;
}
