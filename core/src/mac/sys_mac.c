// SPDX-License-Identifier: GPL-3.0-only
// Couche système macOS : applications .app, Spotlight, signatures, icônes .icns.
#include "internal.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreServices/CoreServices.h>
#include <ImageIO/ImageIO.h>
#include <Security/Security.h>

#include <dirent.h>
#include <errno.h>
#include <fts.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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
    free(bundle_id);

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

kd_status kd_sys_size(const char *path, int64_t *out, const volatile int *cancel)
{
    char *paths[] = {(char *)path, NULL};
    /* FTS_PHYSICAL : les liens symboliques ne sont jamais suivis. */
    FTS *fts = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
    if (fts == NULL) {
        return kd_fail(KD_ERR_IO, "lecture de %s : %s", path, strerror(errno));
    }
    int64_t total = 0;
    FTSENT *e;
    kd_status status = KD_OK;
    while ((e = fts_read(fts)) != NULL) {
        if (cancel != NULL && *cancel) {
            status = kd_fail(KD_ERR_CANCELLED, "mesure annulée");
            break;
        }
        if (e->fts_info == FTS_F) {
            total += (int64_t)e->fts_statp->st_size;
        }
    }
    fts_close(fts);
    if (status == KD_OK) {
        *out = total;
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
