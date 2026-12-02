// SPDX-License-Identifier: GPL-3.0-only
// Exécution sur macOS (F4, F5.5, ADR-028, ADR-030).
#include "internal.h"

#include <CoreFoundation/CoreFoundation.h>

#include <copyfile.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libproc.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

/* Micro-couche Objective-C (appkit.m, ADR-026). */
bool kd_mac_app_running(const char *bundle_path);
bool kd_mac_terminate_app(const char *bundle_path);

/* ---------- Outils ---------- */

kd_status kd_sys_make_dir(const char *path)
{
    if (mkdir(path, 0700) != 0 && errno != EEXIST) {
        return kd_fail(KD_ERR_IO, "création de %s : %s", path, strerror(errno));
    }
    return KD_OK;
}

bool kd_sys_path_exists(const char *path)
{
    struct stat st;
    return lstat(path, &st) == 0;
}

kd_status kd_sys_copy_file(const char *src, const char *dst)
{
    if (copyfile(src, dst, NULL, COPYFILE_ALL | COPYFILE_NOFOLLOW) != 0) {
        return kd_fail(KD_ERR_IO, "sauvegarde de %s : %s", src, strerror(errno));
    }
    return KD_OK;
}

/* Lance un programme système et attend sa fin ; renvoie son code de sortie. */
static int run(const char *const argv[])
{
    pid_t pid;
    if (posix_spawn(&pid, argv[0], NULL, NULL, (char *const *)argv, environ) != 0) {
        return -1;
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* ---------- Suppression sans suivre les liens (F5.5) ---------- */

/* Compare deux chemins sans casse (APFS), en ignorant le préfixe « /private »
 * que macOS ajoute à /var, /tmp et /etc. */
static bool same_real_path(const char *a, const char *b)
{
    if (strncmp(a, "/private/", 9) == 0 && strncmp(b, "/private/", 9) != 0) {
        a += 8;
    }
    if (strncmp(b, "/private/", 9) == 0 && strncmp(a, "/private/", 9) != 0) {
        b += 8;
    }
    return strcasecmp(a, b) == 0;
}

typedef struct {
    const kd_op *op;
    kd_report_fn report;
    void *user;
    const volatile int *cancel;
    int64_t pending; /* octets supprimés pas encore signalés */
} delete_ctx;

static void flush(delete_ctx *ctx, bool force)
{
    if (ctx->report != NULL && ctx->pending > 0 && (force || ctx->pending >= 8 * 1024 * 1024)) {
        ctx->report(ctx->op, "progress", NULL, ctx->pending, ctx->user);
        ctx->pending = 0;
    }
}

static kd_status delete_entry(int parent_fd, const char *name, delete_ctx *ctx);

/* Vide puis supprime le dossier `name` de `parent_fd`, ouvert sans suivre les liens. */
static kd_status delete_dir(int parent_fd, const char *name, delete_ctx *ctx)
{
    int fd = openat(parent_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return kd_fail(KD_ERR_IO, "ouverture de %s : %s", name, strerror(errno));
    }
    int dup_fd = dup(fd);
    DIR *d = dup_fd >= 0 ? fdopendir(dup_fd) : NULL;
    if (d == NULL) {
        if (dup_fd >= 0) {
            close(dup_fd);
        }
        close(fd);
        return kd_fail(KD_ERR_IO, "lecture de %s : %s", name, strerror(errno));
    }
    kd_status st = KD_OK;
    struct dirent *e;
    while (st == KD_OK && (e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        if (ctx->cancel != NULL && *ctx->cancel) {
            st = kd_fail(KD_ERR_CANCELLED, "lot arrêté");
            break;
        }
        st = delete_entry(fd, e->d_name, ctx);
    }
    closedir(d);
    close(fd);
    if (st == KD_OK && unlinkat(parent_fd, name, AT_REMOVEDIR) != 0) {
        st = kd_fail(KD_ERR_IO, "suppression du dossier %s : %s", name, strerror(errno));
    }
    return st;
}

static kd_status delete_entry(int parent_fd, const char *name, delete_ctx *ctx)
{
    struct stat st;
    if (fstatat(parent_fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        return errno == ENOENT ? KD_OK : kd_fail(KD_ERR_IO, "lecture de %s : %s", name, strerror(errno));
    }
    if (S_ISDIR(st.st_mode)) {
        return delete_dir(parent_fd, name, ctx);
    }
    /* Fichier ou lien : le lien est supprimé lui-même, jamais sa cible. */
    if (unlinkat(parent_fd, name, 0) != 0) {
        return kd_fail(KD_ERR_IO, "suppression de %s : %s", name, strerror(errno));
    }
    if (!S_ISLNK(st.st_mode)) {
        ctx->pending += (int64_t)st.st_blocks * 512;
        flush(ctx, false);
    }
    return KD_OK;
}

kd_status kd_sys_delete_path(const char *path, const kd_op *op, kd_report_fn report, void *user,
                             const volatile int *cancel)
{
    if (path == NULL || path[0] != '/') {
        return kd_fail(KD_ERR_REFUSED, "chemin non absolu refusé : %s", path ? path : "(nul)");
    }
    char parent[PATH_MAX];
    snprintf(parent, sizeof parent, "%s", path);
    size_t n = strlen(parent);
    while (n > 1 && parent[n - 1] == '/') {
        parent[--n] = '\0';
    }
    char *slash = strrchr(parent, '/');
    if (slash == NULL || slash[1] == '\0' || strcmp(slash + 1, ".") == 0 || strcmp(slash + 1, "..") == 0) {
        return kd_fail(KD_ERR_REFUSED, "chemin refusé : %s", path);
    }
    char name[NAME_MAX + 1];
    snprintf(name, sizeof name, "%s", slash + 1);
    if (slash == parent) {
        return kd_fail(KD_ERR_REFUSED, "élément à la racine refusé : %s", path);
    }
    *slash = '\0';

    int pfd = open(parent, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (pfd < 0) {
        return kd_fail(KD_ERR_IO, "ouverture de %s : %s", parent, strerror(errno));
    }
    /* Le dossier ouvert doit être exactement celui prévu : un élément du
     * chemin remplacé par un lien depuis l'analyse est refusé. */
    char real[PATH_MAX];
    if (fcntl(pfd, F_GETPATH, real) != 0 || !same_real_path(real, parent)) {
        close(pfd);
        return kd_fail(KD_ERR_REFUSED, "chemin réel différent du chemin prévu : %s", parent);
    }
    delete_ctx ctx = {op, report, user, cancel, 0};
    kd_status st = delete_entry(pfd, name, &ctx);
    flush(&ctx, true);
    close(pfd);
    return st;
}

/* ---------- Opérations propres à macOS ---------- */

kd_status kd_sys_delete_regkey(const char *key)
{
    return kd_fail(KD_ERR_INVALID, "registre sans objet sur macOS : %s", key);
}

kd_status kd_sys_delete_service(const char *name)
{
    return kd_fail(KD_ERR_INVALID, "service Windows sans objet sur macOS : %s", name);
}

kd_status kd_sys_delete_task(const char *name)
{
    return kd_fail(KD_ERR_INVALID, "tâche planifiée sans objet sur macOS : %s", name);
}

kd_status kd_sys_backup_regkey(const char *key, const char *file)
{
    (void)key;
    (void)file;
    return KD_OK;
}

kd_status kd_sys_backup_service(const char *name, const char *file)
{
    (void)name;
    (void)file;
    return KD_OK;
}

kd_status kd_sys_backup_task(const char *name, const char *file)
{
    (void)name;
    (void)file;
    return KD_OK;
}

/* Identifiant de l'utilisateur concerné : celui du client quand le service
 * administrateur agit pour lui (KONDO_CLIENT_UID), sinon le processus courant. */
static uid_t client_uid(void)
{
    const char *env = getenv("KONDO_CLIENT_UID");
    return env != NULL ? (uid_t)strtoul(env, NULL, 10) : getuid();
}

/* Arrête le service décrit par le plist (launchctl bootout), puis le supprime. */
kd_status kd_sys_delete_launchd(const char *plist)
{
    char label[512] = "";
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)plist, (CFIndex)strlen(plist), false);
    CFReadStreamRef stream = url ? CFReadStreamCreateWithFile(NULL, url) : NULL;
    if (stream != NULL && CFReadStreamOpen(stream)) {
        CFPropertyListRef dict = CFPropertyListCreateWithStream(NULL, stream, 0, kCFPropertyListImmutable, NULL, NULL);
        if (dict != NULL) {
            if (CFGetTypeID(dict) == CFDictionaryGetTypeID()) {
                CFStringRef l = CFDictionaryGetValue(dict, CFSTR("Label"));
                if (l != NULL && CFGetTypeID(l) == CFStringGetTypeID()) {
                    CFStringGetCString(l, label, sizeof label, kCFStringEncodingUTF8);
                }
            }
            CFRelease(dict);
        }
        CFReadStreamClose(stream);
    }
    if (stream != NULL) {
        CFRelease(stream);
    }
    if (url != NULL) {
        CFRelease(url);
    }
    if (label[0] != '\0') {
        char target[600];
        if (strncmp(plist, "/Library/LaunchDaemons/", 23) == 0) {
            snprintf(target, sizeof target, "system/%s", label);
        } else {
            snprintf(target, sizeof target, "gui/%u/%s", (unsigned)client_uid(), label);
        }
        const char *argv[] = {"/bin/launchctl", "bootout", target, NULL};
        run(argv); /* échec sans gravité si le service n'était pas chargé */
    }
    return kd_sys_delete_path(plist, NULL, NULL, NULL, NULL);
}

static char *dock_plist_path(void)
{
    const char *home = getenv("HOME");
    if (home == NULL) {
        return NULL;
    }
    size_t n = strlen(home) + 64;
    char *path = malloc(n);
    if (path != NULL) {
        snprintf(path, n, "%s/Library/Preferences/com.apple.dock.plist", home);
    }
    return path;
}

kd_status kd_sys_backup_dock(const char *dir)
{
    CFPreferencesAppSynchronize(CFSTR("com.apple.dock"));
    char *src = dock_plist_path();
    if (src == NULL) {
        return kd_fail(KD_ERR_IO, "dossier personnel introuvable");
    }
    size_t n = strlen(dir) + 32;
    char *dst = malloc(n);
    kd_status st = KD_ERR_NOMEM;
    if (dst != NULL) {
        snprintf(dst, n, "%s/com.apple.dock.plist", dir);
        st = kd_sys_copy_file(src, dst);
    }
    free(src);
    free(dst);
    return st;
}

/* Retire de « persistent-apps » les tuiles qui pointent vers l'app, puis relance le Dock. */
kd_status kd_sys_remove_dock(const char *app_path)
{
    CFArrayRef apps = CFPreferencesCopyAppValue(CFSTR("persistent-apps"), CFSTR("com.apple.dock"));
    if (apps == NULL || CFGetTypeID(apps) != CFArrayGetTypeID()) {
        if (apps != NULL) {
            CFRelease(apps);
        }
        return KD_OK;
    }
    CFMutableArrayRef kept = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    bool removed = false;
    for (CFIndex i = 0; i < CFArrayGetCount(apps); i++) {
        CFDictionaryRef tile = CFArrayGetValueAtIndex(apps, i);
        bool match = false;
        if (CFGetTypeID(tile) == CFDictionaryGetTypeID()) {
            CFDictionaryRef data = CFDictionaryGetValue(tile, CFSTR("tile-data"));
            CFDictionaryRef file = data && CFGetTypeID(data) == CFDictionaryGetTypeID()
                                       ? CFDictionaryGetValue(data, CFSTR("file-data"))
                                       : NULL;
            CFStringRef str = file && CFGetTypeID(file) == CFDictionaryGetTypeID()
                                  ? CFDictionaryGetValue(file, CFSTR("_CFURLString"))
                                  : NULL;
            if (str != NULL && CFGetTypeID(str) == CFStringGetTypeID()) {
                CFURLRef url = CFURLCreateWithString(NULL, str, NULL);
                char path[PATH_MAX];
                if (url != NULL && CFURLGetFileSystemRepresentation(url, true, (UInt8 *)path, sizeof path)) {
                    size_t n = strlen(path);
                    while (n > 1 && path[n - 1] == '/') {
                        path[--n] = '\0';
                    }
                    match = strcmp(path, app_path) == 0;
                }
                if (url != NULL) {
                    CFRelease(url);
                }
            }
        }
        if (match) {
            removed = true;
        } else {
            CFArrayAppendValue(kept, tile);
        }
    }
    if (removed) {
        CFPreferencesSetAppValue(CFSTR("persistent-apps"), kept, CFSTR("com.apple.dock"));
        CFPreferencesAppSynchronize(CFSTR("com.apple.dock"));
        const char *argv[] = {"/usr/bin/killall", "Dock", NULL};
        run(argv);
    }
    CFRelease(kept);
    CFRelease(apps);
    return KD_OK;
}

kd_status kd_sys_forget_receipt(const char *receipt)
{
    char id[512];
    const char *base = strrchr(receipt, '/');
    snprintf(id, sizeof id, "%s", base ? base + 1 : receipt);
    size_t n = strlen(id);
    if (n > 6 && strcmp(id + n - 6, ".plist") == 0) {
        id[n - 6] = '\0';
    }
    const char *argv[] = {"/usr/sbin/pkgutil", "--forget", id, NULL};
    if (run(argv) != 0) {
        return kd_fail(KD_ERR_IO, "pkgutil --forget %s a échoué", id);
    }
    return KD_OK;
}

kd_status kd_sys_run_uninstaller(const kd_app *app, const char *command, bool elevate, int timeout_min,
                                  const volatile int *cancel)
{
    (void)app;
    (void)elevate;
    (void)timeout_min;
    (void)cancel;
    return kd_fail(KD_ERR_INVALID, "désinstalleur d'éditeur non pris en charge sur macOS : %s", command);
}

/* ---------- Apps ouvertes (F4.6) ---------- */

kd_status kd_sys_quit_app(const char *location, const char *bundle_id)
{
    (void)bundle_id;
    for (int attempt = 0; attempt < 3; attempt++) {
        if (!kd_mac_app_running(location)) {
            return KD_OK;
        }
        kd_mac_terminate_app(location); /* comme un Cmd Q */
        for (int i = 0; i < 20 && kd_mac_app_running(location); i++) {
            usleep(100 * 1000);
        }
    }
    return kd_mac_app_running(location) ? kd_fail(KD_ERR_BUSY, "l'app est toujours ouverte") : KD_OK;
}

/* Fermeture forcée : tout processus dont l'exécutable est dans le bundle. */
kd_status kd_sys_force_quit(const char *location)
{
    int count = proc_listallpids(NULL, 0);
    if (count <= 0) {
        return KD_OK;
    }
    pid_t *pids = calloc((size_t)count + 16, sizeof *pids);
    if (pids == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    count = proc_listallpids(pids, (int)(((size_t)count + 16) * sizeof *pids));
    size_t n = strlen(location);
    for (int i = 0; i < count; i++) {
        char path[PROC_PIDPATHINFO_MAXSIZE];
        if (pids[i] > 0 && proc_pidpath(pids[i], path, sizeof path) > 0 && strncmp(path, location, n) == 0 &&
            path[n] == '/') {
            kill(pids[i], SIGKILL);
        }
    }
    free(pids);
    return KD_OK;
}

/* ---------- Fin de lot (F4.10) ---------- */

kd_status kd_sys_end_action(kd_end_action action)
{
    const char *sleep_argv[] = {"/usr/bin/pmset", "sleepnow", NULL};
    const char *restart_argv[] = {"/sbin/shutdown", "-r", "now", NULL};
    const char *halt_argv[] = {"/sbin/shutdown", "-h", "now", NULL};
    const char *const *argv = action == KD_END_SLEEP     ? sleep_argv
                              : action == KD_END_RESTART ? restart_argv
                                                         : halt_argv;
    return run(argv) == 0 ? KD_OK : kd_fail(KD_ERR_IO, "action de fin de lot impossible");
}

void kd_sys_harden(void)
{
}
