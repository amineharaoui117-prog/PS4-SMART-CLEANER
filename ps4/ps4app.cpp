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
#include <orbis/libkernel.h>
#include "../branding.h"
#include <sstream>

/* Declare graphics/controller types before the in-app overlay helpers. */
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include "graphics.h"
#include "png.h"
#include "controller.h"
#include "log.h"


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
static int clean_error_code = 0;
static int ensure_owned_directory(const char *path) {
    struct stat st;
    clean_error_code = 0;
    if (lstat("/data", &st) != 0) { clean_error_code = errno; return 0; }
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) { clean_error_code = ENOTDIR; return 0; }
    if (mkdir(OWN_CACHE_PARENT, 0700) != 0 && errno != EEXIST) { clean_error_code = errno; return 0; }
    if (lstat(OWN_CACHE_PARENT, &st) != 0) { clean_error_code = errno; return 0; }
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) { clean_error_code = ENOTDIR; return 0; }
    if (mkdir(path, 0700) != 0 && errno != EEXIST) { clean_error_code = errno; return 0; }
    if (lstat(path, &st) != 0) { clean_error_code = errno; return 0; }
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) { clean_error_code = ENOTDIR; return 0; }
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
    clean_error_code = 0;
    if (!ensure_owned_directory(path)) {
        printf("%s unavailable; errno=%d. No files changed.\n", label, clean_error_code);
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
/* In-app result overlay: no system message-dialog modules are loaded.
 * A compact built-in 5x7 font keeps the result panel independent of PRX dialogs.
 */
static int message_active = 0;
static char active_message[512];

static const unsigned char *glyph5x7(char c) {
    static const unsigned char blank[7]={0,0,0,0,0,0,0};
    static const unsigned char font[36][7]={
      {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
      {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
      {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
      {14,17,17,15,1,1,14},
      {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
      {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
      {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
      {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
      {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
      {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
      {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
      {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
      {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
    };
    if(c>='0'&&c<='9') return font[(int)(c-'0')];
    if(c>='A'&&c<='Z') return font[10+(int)(c-'A')];
    return blank;
}
static void draw_text5(Scene2D *scene,const char *text,int x,int y,int scale,Color color) {
    for(;*text;++text,x+=6*scale) {
        char c=*text;
        if(c>='a'&&c<='z') c=(char)(c-'a'+'A');
        const unsigned char *g=glyph5x7(c);
        for(int row=0;row<7;++row) for(int col=0;col<5;++col)
            if(g[row]&(1u<<(4-col)))
                scene->DrawRectangle(x+col*scale,y+row*scale,scale,scale,color);
    }
}
static void show_message_window(const char *message_text) {
    snprintf(active_message,sizeof(active_message),"%s",message_text?message_text:"OPERATION FINISHED");
    message_active=1;
}
static void draw_message_overlay(Scene2D *scene) {
    Color panel={2,12,38}, cyan={0,225,255}, white={240,248,255}, muted={120,205,230};
    scene->DrawRectangle(250,300,1420,480,panel);
    scene->DrawRectangle(250,300,1420,7,cyan);
    scene->DrawRectangle(250,773,1420,7,cyan);
    scene->DrawRectangle(250,300,7,480,cyan);
    scene->DrawRectangle(1663,300,7,480,cyan);
    draw_text5(scene,"OPERATION RESULT",330,345,5,cyan);
    int y=440;
    char line[96]; size_t used=0;
    for(const char *p=active_message; ; ++p) {
        if(*p=='\n'||*p=='\0') {
            line[used]='\0';
            if(used) draw_text5(scene,line,330,y,4,white);
            y+=54; used=0;
            if(*p=='\0'||y>690) break;
        } else if(used<sizeof(line)-1) line[used++]=*p;
    }
    draw_text5(scene,"PRESS X TO CONTINUE",330,720,3,muted);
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
    (void)selected;
    background->Draw(scene, 0, 0);
    if (message_active) {
        draw_message_overlay(scene);
        return;
    }
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    Scene2D *scene = new Scene2D(1920, 1080, 4);
    /* Two 1080p XRGB buffers need about 16 MiB. Reserve 32 MiB,
       not 192 MiB, and keep the count aligned with FrameBufferSwap(). */
    if (!scene->Init(0x02000000, 2)) {
        fprintf(stderr, "[STARTUP ERROR] Video/Scene2D initialization failed. Check PS4 video output and OpenOrbis graphics modules.\n");
        /* Display output is unavailable, so report the failure to the debug log. */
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
        /* Controller startup failed; do not enter the main UI without input. */
        return 2;
    }
    PNG *background = new PNG("/app0/assets/images/ui.png");
    int selected = 0;
    int running = 1;
    while (running) {
        /* O exits only. X opens an action result or dismisses its in-app panel. */
        if (controller->Poll()) {
            if (controller->CirclePressed()) {
                running = 0;
            } else if (message_active) {
                if (controller->XPressed()) message_active = 0;
            } else {
                if (controller->DpadUpPressed()) {
                    if (selected > 0) --selected;
                } else if (controller->DpadDownPressed()) {
                    if (selected < 4) ++selected;
                }
                if (controller->XPressed()) {
                    if (selected == 0) {
                        clean_private_cache();
                        char result[256];
                        if (clean_error_code) {
                            snprintf(result, sizeof(result),
                                     "PRIVATE CACHE CLEANUP FAILED\nERROR CODE: %d\nNO FILES WERE CHANGED\nCHECK /DATA ACCESS PERMISSIONS",
                                     clean_error_code);
                        } else {
                            snprintf(result, sizeof(result),
                                     "PRIVATE CACHE CLEANUP FINISHED\nFILES REMOVED: %llu\nSPACE RELEASED: %llu KB\nSKIPPED: %llu\nONLY APP CACHE WAS TOUCHED",
                                     cleaned_files, cleaned_bytes / 1024ULL, clean_skipped);
                        }
                        show_message_window(result);
                    } else if (selected == 1) {
                        audit_storage_mounts();
                        show_message_window("STORAGE AUDIT COMPLETED\nREAD ONLY FILESYSTEM METADATA\nNO SMART TEST OR DISK REPAIR");
                    } else if (selected == 2) {
                        clean_private_temp();
                        char result[256];
                        if (clean_error_code) {
                            snprintf(result, sizeof(result),
                                     "TEMP CLEANUP FAILED\nERROR CODE: %d\nNO FILES WERE CHANGED\nCHECK /DATA ACCESS PERMISSIONS",
                                     clean_error_code);
                        } else {
                            snprintf(result, sizeof(result),
                                     "TEMP FILE CLEANUP FINISHED\nFILES REMOVED: %llu\nSPACE RELEASED: %llu KB\nSKIPPED: %llu\nONLY APP TEMP FOLDER TOUCHED",
                                     cleaned_files, cleaned_bytes / 1024ULL, clean_skipped);
                        }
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
