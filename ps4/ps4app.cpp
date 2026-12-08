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
#include <orbis/Sysmodule.h>
#include <orbis/libkernel.h>
#include "../branding.h"
#include <sstream>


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
#define OWN_TEMP_PATH "/data/PS4-SMART-CLEANER/tmp"
#define CLEAN_MAX_DEPTH 6
#define CLEAN_MAX_FILES 10000
static unsigned long long cleaned_bytes, cleaned_files, clean_skipped;
static int ensure_owned_directory(const char *path) {
    struct stat st;
    if (lstat("/data", &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return 0;
    if (mkdir(OWN_CACHE_PARENT, 0700) != 0 && errno != EEXIST) return 0;
    if (lstat(OWN_CACHE_PARENT, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return 0;
    if (mkdir(path, 0700) != 0 && errno != EEXIST) return 0;
    if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return 0;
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
static void clean_owned_folder(const char *path, const char *label) {
    cleaned_bytes = cleaned_files = clean_skipped = 0;
    if (!ensure_owned_directory(path)) {
        printf("%s unavailable; no files changed.\n", label);
        return;
    }
    clean_owned_cache_dir(path, 0);
    printf("%s cleaned: %llu files, %llu KB released.\n",
           label, cleaned_files, cleaned_bytes / 1024ULL);
    printf("Skipped entries: %llu. Scope: %s only.\n", clean_skipped, path);
}
static void clean_private_cache(void) { clean_owned_folder(OWN_CACHE_PATH, "Private app cache"); }
static void clean_private_temp(void) { clean_owned_folder(OWN_TEMP_PATH, "Private app temporary files"); }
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
/* Native PS4 developer-information dialog.
 * Sysmodule entry points are resolved from libSceSysmodule at runtime:
 * OpenOrbis v0.5.4 declares these APIs but ships no linkable Sysmodule stubs.
 */
typedef uint32_t (*SysLoadInternalFn)(OrbisSysModuleInternal);
typedef int32_t (*SysLoadFn)(OrbisSysModule);
typedef int32_t (*SysUnloadInternalFn)(OrbisSysModuleInternal);
typedef int32_t (*SysUnloadFn)(OrbisSysModule);
typedef int32_t (*DialogInitFn)(void);
typedef int32_t (*DialogOpenFn)(const OrbisMsgDialogParam *);
typedef OrbisCommonDialogStatus (*DialogStatusFn)(void);
typedef int32_t (*DialogResultFn)(OrbisMsgDialogResult *);
typedef int32_t (*DialogCloseFn)(void);
typedef int32_t (*DialogTermFn)(void);

static int find_loaded_module(const char *wanted) {
    OrbisKernelModule ids[128];
    size_t count = 0;
    if (sceKernelGetModuleList(ids, 128, &count) != 0 || count > 128) return -1;
    for (size_t i = 0; i < count; ++i) {
        OrbisKernelModuleInfo info;
        memset(&info, 0, sizeof(info));
        info.size = sizeof(info);
        if (sceKernelGetModuleInfo(ids[i], &info) != 0) continue;
        const char *leaf = strrchr(info.name, '/');
        leaf = leaf ? leaf + 1 : info.name;
        size_t n = strlen(wanted);
        if (!strncmp(leaf, wanted, n) &&
            (!leaf[n] || !strcmp(leaf + n, ".sprx") || !strcmp(leaf + n, ".prx")))
            return (int)ids[i];
    }
    return -1;
}

static int resolve_dialog_symbol(int module, const char *name, void *target, size_t size) {
    void *address = NULL;
    if (module < 0 || size != sizeof(address) ||
        sceKernelDlsym(module, name, &address) != 0 || !address) return -1;
    memcpy(target, &address, size);
    return 0;
}

static void show_message_window(const char *message_text) {
    int common_owned = 0, message_owned = 0;
    int common_module, message_module;
    int32_t sysmodule_module;
    SysLoadInternalFn sys_load_internal = NULL;
    SysLoadFn sys_load = NULL;
    SysUnloadInternalFn sys_unload_internal = NULL;
    SysUnloadFn sys_unload = NULL;
    DialogInitFn common_init = NULL, dialog_init = NULL;
    DialogOpenFn dialog_open = NULL;
    DialogStatusFn dialog_status = NULL;
    DialogStatusFn dialog_update = NULL;
    DialogResultFn dialog_result = NULL;
    DialogCloseFn dialog_close = NULL;
    DialogTermFn dialog_term = NULL;
    OrbisMsgDialogParam param;
    OrbisMsgDialogUserMessageParam user;
    OrbisMsgDialogResult result;
    char message[256];

    /* OpenOrbis v0.5.4 has declarations but no libSceSysmodule.a stubs.
       Load the system PRX through libkernel and resolve its exported APIs. */
    sysmodule_module = (int32_t)sceKernelLoadStartModule(
        "libSceSysmodule.sprx", 0, NULL, 0, NULL, NULL);
    if (sysmodule_module < 0) return;
    if (resolve_dialog_symbol(sysmodule_module, "sceSysmoduleLoadModuleInternal",
                              &sys_load_internal, sizeof(sys_load_internal)) != 0 ||
        resolve_dialog_symbol(sysmodule_module, "sceSysmoduleLoadModule",
                              &sys_load, sizeof(sys_load)) != 0 ||
        resolve_dialog_symbol(sysmodule_module, "sceSysmoduleUnloadModuleInternal",
                              &sys_unload_internal, sizeof(sys_unload_internal)) != 0 ||
        resolve_dialog_symbol(sysmodule_module, "sceSysmoduleUnloadModule",
                              &sys_unload, sizeof(sys_unload)) != 0) return;

    common_module = find_loaded_module("libSceCommonDialog");
    if (common_module < 0) {
        if (sys_load_internal(ORBIS_SYSMODULE_INTERNAL_COMMON_DIALOG) != 0) return;
        common_owned = 1;
        common_module = find_loaded_module("libSceCommonDialog");
    }
    if (resolve_dialog_symbol(common_module, "sceCommonDialogInitialize",
                              &common_init, sizeof(common_init)) != 0) goto cleanup;
    if (common_init() != 0) goto cleanup;

    message_module = find_loaded_module("libSceMsgDialog");
    if (message_module < 0) {
        if (sys_load(ORBIS_SYSMODULE_MESSAGE_DIALOG) != 0) goto cleanup;
        message_owned = 1;
        message_module = find_loaded_module("libSceMsgDialog");
    }
    if (resolve_dialog_symbol(message_module, "sceMsgDialogInitialize",
                              &dialog_init, sizeof(dialog_init)) != 0 ||
        resolve_dialog_symbol(message_module, "sceMsgDialogOpen",
                              &dialog_open, sizeof(dialog_open)) != 0 ||
        resolve_dialog_symbol(message_module, "sceMsgDialogGetStatus",
                              &dialog_status, sizeof(dialog_status)) != 0 ||
        resolve_dialog_symbol(message_module, "sceMsgDialogUpdateStatus",
                              &dialog_update, sizeof(dialog_update)) != 0 ||
        resolve_dialog_symbol(message_module, "sceMsgDialogGetResult",
                              &dialog_result, sizeof(dialog_result)) != 0 ||
        resolve_dialog_symbol(message_module, "sceMsgDialogClose",
                              &dialog_close, sizeof(dialog_close)) != 0 ||
        resolve_dialog_symbol(message_module, "sceMsgDialogTerminate",
                              &dialog_term, sizeof(dialog_term)) != 0) goto cleanup;

    memset(&param, 0, sizeof(param));
    memset(&user, 0, sizeof(user));
    memset(&result, 0, sizeof(result));
    snprintf(message, sizeof(message), "%s", message_text ? message_text : "PS4 SMART CLEANER");
    user.buttonType = ORBIS_MSG_DIALOG_BUTTON_TYPE_OK;
    user.msg = message;
    param.baseParam.size = sizeof(param.baseParam);
    param.baseParam.magic = ORBIS_COMMON_DIALOG_MAGIC_NUMBER;
    param.size = sizeof(param);
    param.mode = ORBIS_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &user;

    if (dialog_init() == 0) {
        if (dialog_open(&param) == 0) {
            while (dialog_status() == ORBIS_COMMON_DIALOG_STATUS_RUNNING) {
                dialog_update();
                sceKernelUsleep(100000);
            }
            dialog_result(&result);
            dialog_close();
        }
        dialog_term();
    }

cleanup:
    if (message_owned) sys_unload(ORBIS_SYSMODULE_MESSAGE_DIALOG);
    if (common_owned) sys_unload_internal(ORBIS_SYSMODULE_INTERNAL_COMMON_DIALOG);
}

static void show_developer_window(void) {
    char text[256];
    snprintf(text, sizeof(text),
             "PS4 SMART CLEANER\n\nDeveloper: %s\nContact: %s\n\nSafe private cache and temporary-file cleaner",
             APP_DEVELOPER_NAME, APP_DEVELOPER_PHONE);
    show_message_window(text);
}
static void show_settings_window(void) {
    show_message_window(
        "Safety settings\n\nSafe mode is always enabled.\n"
        "Only these app-owned folders can be cleaned:\n"
        "/data/PS4-SMART-CLEANER/cache\n"
        "/data/PS4-SMART-CLEANER/tmp\n\n"
        "System files, games, saved data and GoldHEN are never touched.\n"
        "Storage inspection is read-only; no SMART test or disk repair is performed.");
}

#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include "graphics.h"
#include "png.h"
#include "controller.h"
#include "log.h"

std::stringstream debugLogStream;
static int frameID = 0;

static void draw_outline(Scene2D *scene, int x, int y, int w, int h, Color color) {
    const int t = 5;
    scene->DrawRectangle(x, y, w, t, color);
    scene->DrawRectangle(x, y + h - t, w, t, color);
    scene->DrawRectangle(x, y, t, h, color);
    scene->DrawRectangle(x + w - t, y, t, h, color);
}

static void draw_frame(Scene2D *scene, PNG *background, int selected) {
    Color cyan = { 0, 225, 255 };
    background->Draw(scene, 0, 0);
    /* A compact side marker replaces the large rectangular focus frame. */
    scene->DrawRectangle(1038, 160 + selected * 140, 12, 118, cyan);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    Scene2D *scene = new Scene2D(1920, 1080, 4);
    /* Two 1080p XRGB buffers need about 16 MiB. Reserve 32 MiB,
       not 192 MiB, and keep the count aligned with FrameBufferSwap(). */
    if (!scene->Init(0x02000000, 2)) {
        fprintf(stderr, "[STARTUP ERROR] Video/Scene2D initialization failed. Check PS4 video output and OpenOrbis graphics modules.\n");
        /* Use the native system dialog as a fallback when the custom TV renderer
           cannot start, so the user gets a visible reason instead of silent exit. */
        show_message_window("PS4 SMART CLEANER - STARTUP ERROR\n\nCould not initialize the TV display (Scene2D).\n\nCheck the HDMI/TV output and restart the application.\nIf this repeats, send the startup log to the developer.");
        return 1;
    }
    /* The OpenOrbis Scene2D helper does not initialize its active buffer index.
       Select buffer 0 before the first draw; otherwise DrawPixel may write to
       an undefined framebuffer and the TV UI can remain blank. */
    scene->SetActiveFrameBuffer(0);
    scene->FrameBufferFill((Color){ 3, 12, 37 });
    Controller *controller = new Controller();
    if (!controller->Init(-1)) {
        fprintf(stderr, "[STARTUP ERROR] DualShock 4 initialization failed. Pad library or active-user controller handle could not be opened.\n");
        show_message_window("PS4 SMART CLEANER - STARTUP ERROR\n\nCould not initialize the DualShock 4 controller.\n\nMake sure the controller is paired, press the PS button, and sign in to an active PS4 user. Then close and restart this application.\n\nNo cleaning operation was started.");
        return 2;
    }
    PNG *background = new PNG("/app0/assets/images/ui.png");
    int selected = 0;
    int running = 1;
    while (running) {
        /* Poll once per frame. Failed reads cannot become phantom key presses. */
        if (controller->Poll()) {
            if (controller->DpadUpPressed()) {
                if (selected > 0) --selected;
            } else if (controller->DpadDownPressed()) {
                if (selected < 4) ++selected;
            }

            if (controller->CirclePressed()) {
                running = 0;
            } else if (controller->XPressed()) {
                if (selected == 0) {
                    clean_private_cache();
                    char result[256];
                    snprintf(result, sizeof(result),
                             "Private cache cleanup finished.\nFiles removed: %llu\nSpace released: %llu KB\nSkipped: %llu\nOnly the app-owned cache was touched.",
                             cleaned_files, cleaned_bytes / 1024ULL, clean_skipped);
                    show_message_window(result);
                } else if (selected == 1) {
                    audit_storage_mounts();
                    show_message_window("Storage audit completed.\nRead-only filesystem capacity and free-space metadata only.\nNo SMART test, bad-sector scan, or disk repair was performed.");
                } else if (selected == 2) {
                    clean_private_temp();
                    char result[256];
                    snprintf(result, sizeof(result),
                             "Private temporary-file cleanup finished.\nFiles removed: %llu\nSpace released: %llu KB\nSkipped: %llu\nOnly the app-owned tmp folder was touched.",
                             cleaned_files, cleaned_bytes / 1024ULL, clean_skipped);
                    show_message_window(result);
                } else if (selected == 3) {
                    show_settings_window();
                } else if (selected == 4) {
                    show_developer_window();
                }
            } else if (controller->StartPressed()) {
                show_developer_window();
            }
        }
        draw_frame(scene, background, selected);
        scene->SubmitFlip(frameID);
        scene->FrameWait(frameID);
        scene->FrameBufferSwap();
        ++frameID;
        sceKernelUsleep(30000);
    }
    return 0;
}
