// SPDX-License-Identifier: GPL-3.0-only
// Couche système macOS : applications .app, Spotlight, signatures, icônes .icns.
#include "internal.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreServices/CoreServices.h>
#include <ImageIO/ImageIO.h>
#include <Security/Security.h>

#include <dirent.h>
#include <stdbool.h>
#include <errno.h>
#include <fts.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---------- Outils CoreFoundation ---------- */

static char *cfstring_to_utf8(CFStringRef s)
{
    if (s == NULL || CFGetTypeID(s) != CFStringGetTypeID()) {
        return NULL;
    }
    CFIndex max = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
    char *buf = malloc((size_t)max);
    if (buf != NULL && !CFStringGetCString(s, buf, max, kCFStringEncodingUTF8)) {
        free(buf);
        buf = NULL;
    }
    return buf;
}

static CFURLRef url_from_path(const char *path, bool is_dir)
{
    return CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), is_dir);
}

static int64_t cfdate_to_unix(CFTypeRef value)
{
    if (value == NULL || CFGetTypeID(value) != CFDateGetTypeID()) {
        return 0;
    }
    return (int64_t)(CFDateGetAbsoluteTime((CFDateRef)value) + kCFAbsoluteTimeIntervalSince1970);
}

/* ---------- Éditeur : nom du signataire (F1.4) ---------- */

/* « Developer ID Application: Google LLC (EQHXZ8M8AV) » → « Google LLC ». */
static char *publisher_from_signature(const char *bundle_path)
{
    CFURLRef url = url_from_path(bundle_path, true);
    if (url == NULL) {
        return NULL;
    }
    char *publisher = NULL;
    SecStaticCodeRef code = NULL;
    CFDictionaryRef info = NULL;
    if (SecStaticCodeCreateWithPath(url, kSecCSDefaultFlags, &code) == errSecSuccess &&
        SecCodeCopySigningInformation(code, kSecCSSigningInformation, &info) == errSecSuccess && info != NULL) {
        CFArrayRef certs = CFDictionaryGetValue(info, kSecCodeInfoCertificates);
        if (certs != NULL && CFArrayGetCount(certs) > 0) {
            SecCertificateRef leaf = (SecCertificateRef)CFArrayGetValueAtIndex(certs, 0);
            CFStringRef summary = SecCertificateCopySubjectSummary(leaf);
            char *s = cfstring_to_utf8(summary);
            if (summary != NULL) {
                CFRelease(summary);
            }
            if (s != NULL) {
                if (strcmp(s, "Software Signing") == 0) {
                    publisher = kd_strdup("Apple");
                } else if (strncmp(s, "Apple ", 6) != 0) {
                    /* Les apps du Mac App Store sont signées par Apple : éditeur inconnu ici. */
                    const char *start = strstr(s, ": ");
                    start = start ? start + 2 : s;
                    publisher = kd_strdup(start);
                    char *team = publisher ? strrchr(publisher, '(') : NULL;
                    if (team != NULL && team > publisher && team[-1] == ' ') {
                        team[-1] = '\0';
                    }
                }
                free(s);
            }
        }
    }
    if (info != NULL) {
        CFRelease(info);
    }
    if (code != NULL) {
        CFRelease(code);
    }
    CFRelease(url);
    return publisher;
}

/* ---------- Inventaire (F1.1, F1.4, F1.5) ---------- */

static kd_status add_bundle(const char *path, const struct stat *st, kd_app_list *out)
{
    kd_app app = {0};
    app.source = KD_SOURCE_MAC;
    app.declared_size = -1;
    app.location = kd_strdup(path);
    app.icon = kd_strdup(path);

    /* Nom affiché par le Finder : le nom du bundle sans « .app ». */
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    app.name = kd_strdup(base);
    if (app.name != NULL) {
        size_t n = strlen(app.name);
        if (n > 4 && strcmp(app.name + n - 4, ".app") == 0) {
            app.name[n - 4] = '\0';
        }
    }

    CFURLRef url = url_from_path(path, true);
    CFBundleRef bundle = url ? CFBundleCreate(NULL, url) : NULL;
    CFDictionaryRef plist = bundle ? CFBundleGetInfoDictionary(bundle) : NULL;
    char *bundle_id = NULL;
    if (plist != NULL) {
        bundle_id = cfstring_to_utf8(CFDictionaryGetValue(plist, kCFBundleIdentifierKey));
        app.version = cfstring_to_utf8(CFDictionaryGetValue(plist, CFSTR("CFBundleShortVersionString")));
    }
    if (bundle != NULL) {
        CFRelease(bundle);
    }
    if (url != NULL) {
        CFRelease(url);
    }

    app.publisher = publisher_from_signature(path);
    /* Les apps d'Apple distribuées par l'App Store (Xcode…) ne portent pas le
     * nom d'Apple dans leur certificat : on le déduit de l'identifiant. */
    if (app.publisher == NULL && bundle_id != NULL && strncmp(bundle_id, "com.apple.", 10) == 0) {
        app.publisher = kd_strdup("Apple");
    }

    size_t idn = strlen(path) + (bundle_id ? strlen(bundle_id) : 0) + 8;
    app.id = malloc(idn);
    if (app.id != NULL) {
        /* L'identifiant du bundle peut exister en deux exemplaires (deux
         * dossiers) : le chemin le complète pour rester unique. */
        snprintf(app.id, idn, "mac:%s:%s", bundle_id ? bundle_id : "", path);
    }
    app.bundle_id = bundle_id; /* la structure prend la chaîne */

    CFStringRef cfpath = CFStringCreateWithFileSystemRepresentation(NULL, path);
    MDItemRef item = cfpath ? MDItemCreate(NULL, cfpath) : NULL;
    if (item != NULL) {
        CFTypeRef added = MDItemCopyAttribute(item, kMDItemDateAdded);
        CFTypeRef used = MDItemCopyAttribute(item, kMDItemLastUsedDate);
        CFTypeRef size = MDItemCopyAttribute(item, CFSTR("kMDItemLogicalSize"));
        if (size == NULL) {
            size = MDItemCopyAttribute(item, CFSTR("kMDItemPhysicalSize"));
        }
        app.install_date = cfdate_to_unix(added);
        app.last_used = cfdate_to_unix(used);
        if (size != NULL && CFGetTypeID(size) == CFNumberGetTypeID()) {
            long long bytes = 0;
            if (CFNumberGetValue(size, kCFNumberLongLongType, &bytes) && bytes > 0) {
                app.declared_size = bytes;
            }
        }
        if (added) CFRelease(added);
        if (used) CFRelease(used);
        if (size) CFRelease(size);
        CFRelease(item);
    }
    if (cfpath != NULL) {
        CFRelease(cfpath);
    }
    if (app.install_date == 0) {
        app.install_date = (int64_t)st->st_birthtimespec.tv_sec;
    }

    if (app.id == NULL || app.name == NULL || app.location == NULL || app.icon == NULL) {
        kd_app_clear(&app);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    kd_status status = kd_app_list_push(out, &app);
    if (status != KD_OK) {
        kd_app_clear(&app);
    }
    return status;
}

/* Parcourt `dir` à la recherche de bundles .app, sans entrer dans les bundles
 * ni suivre les liens. `depth` limite la descente dans les sous-dossiers
 * (par exemple /Applications/Adobe Photoshop/Photoshop.app). */
static kd_status scan_dir(const char *dir, int depth, kd_app_list *out)
{
    DIR *d = opendir(dir);
    if (d == NULL) {
        return KD_OK; /* dossier absent ou illisible : rien à lister */
    }
    kd_status status = KD_OK;
    struct dirent *e;
    while (status == KD_OK && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') {
            continue;
        }
        char path[4096];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
            continue; /* les liens (comme Safari) ne sont pas suivis */
        }
        size_t n = strlen(e->d_name);
        if (n > 4 && strcmp(e->d_name + n - 4, ".app") == 0) {
            /* Les apps protégées par SIP ne sont jamais proposées (F1.6). */
            if (st.st_flags & SF_RESTRICTED) {
                continue;
            }
            status = add_bundle(path, &st, out);
        } else if (depth > 0) {
            status = scan_dir(path, depth - 1, out);
        }
    }
    closedir(d);
    return status;
}

kd_status kd_sys_inventory(kd_app_list *out)
{
    kd_status status = scan_dir("/Applications", 1, out);
    const char *home = getenv("HOME");
    if (status == KD_OK && home != NULL) {
        char user_apps[4096];
        snprintf(user_apps, sizeof user_apps, "%s/Applications", home);
        status = scan_dir(user_apps, 1, out);
    }
    return status;
}

/* ---------- Tailles (F1.5, F5.5) ---------- */

kd_status kd_sys_size(const char *path, int64_t *out, int64_t *files, const volatile int *cancel)
{
    char *paths[] = {(char *)path, NULL};
    /* FTS_PHYSICAL : les liens symboliques ne sont jamais suivis. */
    FTS *fts = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
    if (fts == NULL) {
        return kd_fail(KD_ERR_IO, "lecture de %s : %s", path, strerror(errno));
    }
    int64_t total = 0, count = 0;
    FTSENT *e;
    kd_status status = KD_OK;
    while ((e = fts_read(fts)) != NULL) {
        if (cancel != NULL && *cancel) {
            status = kd_fail(KD_ERR_CANCELLED, "mesure annulée");
            break;
        }
        if (e->fts_info == FTS_F) {
            /* Place réellement occupée (F1.5) : un fichier creux, comme
             * l'image disque de Docker, annonce bien plus qu'il n'occupe. */
            total += (int64_t)e->fts_statp->st_blocks * 512;
            count++;
        }
    }
    fts_close(fts);
    if (status == KD_OK) {
        *out = total;
        if (files != NULL) {
            *files = count;
        }
    }
    return status;
}

kd_status kd_sys_mtime(const char *path, int64_t *out)
{
    struct stat st;
    if (lstat(path, &st) != 0) {
        return kd_fail(KD_ERR_IO, "lecture de %s : %s", path, strerror(errno));
    }
    *out = (int64_t)st.st_mtimespec.tv_sec;
    return KD_OK;
}

/* ---------- Icônes (F1.4) ---------- */

static CFURLRef icon_url(const char *bundle_path)
{
    CFURLRef url = url_from_path(bundle_path, true);
    CFBundleRef bundle = url ? CFBundleCreate(NULL, url) : NULL;
    CFURLRef icon = NULL;
    if (bundle != NULL) {
        CFStringRef name = CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("CFBundleIconFile"));
        if (name != NULL && CFGetTypeID(name) == CFStringGetTypeID()) {
            icon = CFBundleCopyResourceURL(bundle, name, CFSTR("icns"), NULL);
            if (icon == NULL) {
                icon = CFBundleCopyResourceURL(bundle, name, NULL, NULL);
            }
        }
        if (icon == NULL) {
            icon = CFBundleCopyResourceURL(bundle, CFSTR("AppIcon"), CFSTR("icns"), NULL);
        }
        CFRelease(bundle);
    }
    if (url != NULL) {
        CFRelease(url);
    }
    return icon;
}

kd_status kd_sys_icon(const kd_app *app, int size, kd_image *out)
{
    if (app->icon == NULL) {
        return kd_fail(KD_ERR_NOT_FOUND, "pas d'icône");
    }
    CFURLRef url = icon_url(app->icon);
    if (url == NULL) {
        return kd_fail(KD_ERR_NOT_FOUND, "pas d'icône pour %s", app->name);
    }
    CGImageSourceRef src = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (src == NULL) {
        return kd_fail(KD_ERR_IO, "icône illisible pour %s", app->name);
    }

    /* La plus petite image au moins aussi grande que demandé, sinon la plus grande. */
    size_t count = CGImageSourceGetCount(src);
    size_t best = 0;
    long best_w = 0;
    for (size_t i = 0; i < count; i++) {
        CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(src, i, NULL);
        long w = 0;
        if (props != NULL) {
            CFNumberRef n = CFDictionaryGetValue(props, kCGImagePropertyPixelWidth);
            if (n != NULL) {
                CFNumberGetValue(n, kCFNumberLongType, &w);
            }
            CFRelease(props);
        }
        bool better = best_w < size ? w > best_w : (w >= size && w < best_w);
        if (i == 0 || better) {
            best = i;
            best_w = w;
        }
    }
    CGImageRef image = count ? CGImageSourceCreateImageAtIndex(src, best, NULL) : NULL;
    CFRelease(src);
    if (image == NULL) {
        return kd_fail(KD_ERR_IO, "icône illisible pour %s", app->name);
    }

    uint8_t *pixels = calloc((size_t)size * (size_t)size, 4);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = pixels && space
                           ? CGBitmapContextCreate(pixels, (size_t)size, (size_t)size, 8, (size_t)size * 4, space,
                                                   kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big)
                           : NULL;
    kd_status status = KD_OK;
    if (ctx != NULL) {
        CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
        CGContextDrawImage(ctx, CGRectMake(0, 0, size, size), image);
        CGContextRelease(ctx);
        out->width = size;
        out->height = size;
        out->rgba = pixels;
    } else {
        free(pixels);
        status = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    if (space != NULL) {
        CGColorSpaceRelease(space);
    }
    CGImageRelease(image);
    return status;
}

/* ---------- Dossier de données (ADR-024) ---------- */

kd_status kd_sys_data_dir(char **out)
{
    const char *home = getenv("HOME");
    if (home == NULL) {
        return kd_fail(KD_ERR_IO, "dossier personnel introuvable");
    }
    char path[4096];
    snprintf(path, sizeof path, "%s/Library/Application Support/Kondo", home);
    if (mkdir(path, 0700) != 0 && errno != EEXIST) {
        return kd_fail(KD_ERR_IO, "création de %s : %s", path, strerror(errno));
    }
    *out = kd_strdup(path);
    return *out ? KD_OK : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
}

/* ---------- Candidats aux restes (F3.1) ---------- */

/* Retire un suffixe connu (« .plist », « .savedState »…) du nom comparé. */
static void strip_suffix(char *name)
{
    static const char *const suffixes[] = {".plist", ".savedState", ".binarycookies", ".bom", ".app"};
    size_t n = strlen(name);
    for (size_t i = 0; i < sizeof suffixes / sizeof suffixes[0]; i++) {
        size_t s = strlen(suffixes[i]);
        if (n > s && strcmp(name + n - s, suffixes[i]) == 0) {
            name[n - s] = '\0';
            return;
        }
    }
}

/* Vrai si le dossier existe et contient au moins un élément visible. */
static bool dir_has_entries(const char *path)
{
    DIR *d = opendir(path);
    if (d == NULL) {
        return false;
    }
    bool found = false;
    struct dirent *e;
    while (!found && (e = readdir(d)) != NULL) {
        found = e->d_name[0] != '.';
    }
    closedir(d);
    return found;
}

typedef struct {
    kd_leftover_kind kind; /* KD_LEFTOVER_FILE : fichier ou dossier selon l'entrée */
    kd_leftover_role role;
    bool admin;
    bool hidden_only;      /* dossier personnel : seulement les entrées cachées */
    bool containers;       /* repérer Data/Documents (F4.2) */
    bool weak;             /* voir kd_candidate.weak */
} scan_opts;

static kd_status scan_root(kd_candidate_list *out, const char *root, int depth, const char *parent,
                           const scan_opts *o, const volatile int *cancel)
{
    DIR *d = opendir(root);
    if (d == NULL) {
        return KD_OK; /* absent ou illisible : rien à proposer */
    }
    static const char *const skip_hidden[] = {
        ".", "..", ".Trash", ".ssh", ".gnupg", ".DS_Store", ".CFUserTextEncoding", ".zsh_history",
        ".zshrc", ".zprofile", ".zsh_sessions", ".bash_history", ".bashrc", ".bash_profile", ".profile",
        ".gitconfig", ".config", ".cache", ".local",
    };
    kd_status st = KD_OK;
    struct dirent *e;
    while (st == KD_OK && (e = readdir(d)) != NULL) {
        if (cancel != NULL && *cancel) {
            st = kd_fail(KD_ERR_CANCELLED, "analyse annulée");
            break;
        }
        bool hidden = e->d_name[0] == '.';
        bool skip = o->hidden_only ? !hidden : hidden;
        for (size_t i = 0; !skip && o->hidden_only && i < sizeof skip_hidden / sizeof skip_hidden[0]; i++) {
            skip = strcmp(e->d_name, skip_hidden[i]) == 0;
        }
        if (skip) {
            continue;
        }
        char path[4096];
        snprintf(path, sizeof path, "%s/%s", root, e->d_name);
        struct stat lst;
        if (lstat(path, &lst) != 0 || S_ISLNK(lst.st_mode)) {
            continue; /* un lien n'est jamais proposé ni suivi (F5.5) */
        }
        bool is_dir = S_ISDIR(lst.st_mode);
        char name[1024];
        snprintf(name, sizeof name, "%s", e->d_name);
        strip_suffix(name);
        kd_leftover_kind kind = o->kind == KD_LEFTOVER_FILE ? (is_dir ? KD_LEFTOVER_DIR : KD_LEFTOVER_FILE) : o->kind;
        st = kd_candidate_add(out, kind, o->role, path, name, parent);
        if (st != KD_OK) {
            break;
        }
        kd_candidate *c = &out->items[out->count - 1];
        c->needs_admin = o->admin;
        c->weak = o->weak;
        if (o->containers && is_dir) {
            char docs[4200];
            snprintf(docs, sizeof docs, "%s/Data/Documents", path);
            c->has_documents = dir_has_entries(docs);
        }
        /* Second niveau : dossiers d'éditeur (« Google/AndroidStudio2024.1 »). */
        if (depth > 1 && is_dir) {
            scan_opts sub = *o;
            sub.hidden_only = false;
            st = scan_root(out, path, depth - 1, e->d_name, &sub, cancel);
        }
    }
    closedir(d);
    return st;
}

/* Icône de l'app dans le Dock (préférences du Dock, lecture seule). */
static kd_status add_dock_candidate(const kd_app *app, kd_candidate_list *out)
{
    if (app->location == NULL) {
        return KD_OK;
    }
    CFArrayRef apps = CFPreferencesCopyAppValue(CFSTR("persistent-apps"), CFSTR("com.apple.dock"));
    if (apps == NULL) {
        return KD_OK;
    }
    kd_status st = KD_OK;
    if (CFGetTypeID(apps) == CFArrayGetTypeID()) {
        for (CFIndex i = 0; i < CFArrayGetCount(apps); i++) {
            CFDictionaryRef tile = CFArrayGetValueAtIndex(apps, i);
            if (CFGetTypeID(tile) != CFDictionaryGetTypeID()) {
                continue;
            }
            CFDictionaryRef data = CFDictionaryGetValue(tile, CFSTR("tile-data"));
            CFDictionaryRef file = data && CFGetTypeID(data) == CFDictionaryGetTypeID()
                                       ? CFDictionaryGetValue(data, CFSTR("file-data"))
                                       : NULL;
            CFStringRef str = file && CFGetTypeID(file) == CFDictionaryGetTypeID()
                                  ? CFDictionaryGetValue(file, CFSTR("_CFURLString"))
                                  : NULL;
            if (str == NULL || CFGetTypeID(str) != CFStringGetTypeID()) {
                continue;
            }
            CFURLRef url = CFURLCreateWithString(NULL, str, NULL);
            char path[4096];
            bool ok = url && CFURLGetFileSystemRepresentation(url, true, (UInt8 *)path, sizeof path);
            if (url != NULL) {
                CFRelease(url);
            }
            size_t n = ok ? strlen(path) : 0;
            while (n > 1 && path[n - 1] == '/') {
                path[--n] = '\0';
            }
            if (ok && strcmp(path, app->location) == 0) {
                st = kd_candidate_add(out, KD_LEFTOVER_DOCK, KD_ROLE_DOCK, "Dock", app->name, NULL);
                if (st == KD_OK) {
                    out->items[out->count - 1].owned = true;
                }
                break;
            }
        }
    }
    CFRelease(apps);
    return st;
}

kd_status kd_sys_candidates(const kd_app *app, kd_candidate_list *out, const volatile int *cancel)
{
    const char *home = getenv("HOME");
    if (home == NULL) {
        return kd_fail(KD_ERR_IO, "dossier personnel introuvable");
    }
    char path[4096];
    kd_status st = KD_OK;

    /* Le bundle de l'app lui-même. */
    if (app->location != NULL) {
        st = kd_candidate_add(out, KD_LEFTOVER_DIR, KD_ROLE_APP, app->location, app->name, NULL);
        if (st == KD_OK) {
            out->items[out->count - 1].owned = true;
        }
    }

    static const struct {
        const char *dir; /* relatif à ~/Library */
        int depth;
        kd_leftover_role role;
        bool containers;
    } user_lib[] = {
        {"Application Support", 2, KD_ROLE_DATA, false},
        {"Caches", 2, KD_ROLE_CACHE, false},
        {"Preferences", 1, KD_ROLE_PREFERENCES, false},
        {"Logs", 2, KD_ROLE_LOGS, false},
        {"Containers", 1, KD_ROLE_CONTAINER, true},
        {"Group Containers", 1, KD_ROLE_CONTAINER, false},
        {"Saved Application State", 1, KD_ROLE_STATE, false},
        {"Cookies", 1, KD_ROLE_DATA, false},
        {"WebKit", 1, KD_ROLE_CACHE, false},
        {"HTTPStorages", 1, KD_ROLE_CACHE, false},
        {"Application Scripts", 1, KD_ROLE_DATA, false},
    };
    for (size_t i = 0; st == KD_OK && i < sizeof user_lib / sizeof user_lib[0]; i++) {
        scan_opts o = {KD_LEFTOVER_FILE, user_lib[i].role, false, false, user_lib[i].containers, false};
        snprintf(path, sizeof path, "%s/Library/%s", home, user_lib[i].dir);
        st = scan_root(out, path, user_lib[i].depth, NULL, &o, cancel);
    }

    static const struct {
        const char *dir;
        int depth;
        kd_leftover_kind kind;
        kd_leftover_role role;
    } system_lib[] = {
        {"/Library/Application Support", 2, KD_LEFTOVER_FILE, KD_ROLE_DATA},
        {"/Library/Caches", 1, KD_LEFTOVER_FILE, KD_ROLE_CACHE},
        {"/Library/Preferences", 1, KD_LEFTOVER_FILE, KD_ROLE_PREFERENCES},
        {"/Library/Logs", 1, KD_LEFTOVER_FILE, KD_ROLE_LOGS},
        {"/Library/LaunchAgents", 1, KD_LEFTOVER_LAUNCHD, KD_ROLE_STARTUP},
        {"/Library/LaunchDaemons", 1, KD_LEFTOVER_LAUNCHD, KD_ROLE_STARTUP},
        {"/Library/PrivilegedHelperTools", 1, KD_LEFTOVER_FILE, KD_ROLE_HELPER},
    };
    for (size_t i = 0; st == KD_OK && i < sizeof system_lib / sizeof system_lib[0]; i++) {
        scan_opts o = {system_lib[i].kind, system_lib[i].role, true, false, false, false};
        st = scan_root(out, system_lib[i].dir, system_lib[i].depth, NULL, &o, cancel);
    }

    if (st == KD_OK) {
        scan_opts o = {KD_LEFTOVER_LAUNCHD, KD_ROLE_STARTUP, false, false, false, false};
        snprintf(path, sizeof path, "%s/Library/LaunchAgents", home);
        st = scan_root(out, path, 1, NULL, &o, cancel);
    }

    /* Dossier personnel : dossiers cachés (« .android »…), plus le contenu de
     * .config, .cache et .local/share. */
    if (st == KD_OK) {
        scan_opts o = {KD_LEFTOVER_FILE, KD_ROLE_DATA, false, true, false, true};
        st = scan_root(out, home, 1, NULL, &o, cancel);
    }
    static const char *const xdg[] = {".config", ".cache", ".local/share"};
    for (size_t i = 0; st == KD_OK && i < sizeof xdg / sizeof xdg[0]; i++) {
        scan_opts o = {KD_LEFTOVER_FILE, i == 1 ? KD_ROLE_CACHE : KD_ROLE_DATA, false, false, false, true};
        snprintf(path, sizeof path, "%s/%s", home, xdg[i]);
        st = scan_root(out, path, 1, NULL, &o, cancel);
    }

    /* Reçus d'installation .pkg (les .bom doublent les .plist). */
    if (st == KD_OK) {
        DIR *d = opendir("/var/db/receipts");
        struct dirent *e;
        while (d != NULL && st == KD_OK && (e = readdir(d)) != NULL) {
            size_t n = strlen(e->d_name);
            if (n <= 6 || strcmp(e->d_name + n - 6, ".plist") != 0) {
                continue;
            }
            char name[1024];
            snprintf(name, sizeof name, "%s", e->d_name);
            strip_suffix(name);
            snprintf(path, sizeof path, "/var/db/receipts/%s", e->d_name);
            st = kd_candidate_add(out, KD_LEFTOVER_RECEIPT, KD_ROLE_RECEIPT, path, name, NULL);
            if (st == KD_OK) {
                out->items[out->count - 1].needs_admin = true;
            }
        }
        if (d != NULL) {
            closedir(d);
        }
    }

    if (st == KD_OK) {
        st = add_dock_candidate(app, out);
    }
    return st;
}

/* ---------- Plan (ADR-030) ---------- */

kd_trust kd_sys_uninstaller_trust(const kd_app *app, char **signer)
{
    (void)app;
    *signer = NULL;
    return KD_TRUST_NONE; /* pas de désinstalleur d'éditeur sur Mac pour l'instant */
}

/* Droits nécessaires si l'élément n'appartient pas à l'utilisateur, ou si son
 * dossier parent n'est pas modifiable par lui (apps installées par paquet). */
bool kd_sys_path_needs_admin(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) {
        return false; /* absent : rien à supprimer */
    }
    if (st.st_uid != getuid()) {
        return true;
    }
    char parent[4096];
    snprintf(parent, sizeof parent, "%s", path);
    char *slash = strrchr(parent, '/');
    if (slash == NULL || slash == parent) {
        return true;
    }
    *slash = '\0';
    return access(parent, W_OK) != 0;
}
