// SPDX-License-Identifier: GPL-3.0-only
// Couche système Windows : registre Uninstall, tailles, icônes, dossier de données.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include "internal.h"

#include <windows.h>
#include <winsvc.h>
#include <wintrust.h>
#include <softpub.h>
#include <msi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <powrprof.h>
#include <winternl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* ---------- Conversions UTF-8 / UTF-16 ---------- */

static char *utf16_to_utf8(const wchar_t *w)
{
    if (w == NULL) {
        return NULL;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) {
        return NULL;
    }
    char *s = malloc((size_t)n);
    if (s != NULL) {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    }
    return s;
}

static wchar_t *utf8_to_utf16(const char *s)
{
    if (s == NULL) {
        return NULL;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (w != NULL) {
        MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    }
    return w;
}

static int64_t filetime_to_unix(FILETIME ft)
{
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (int64_t)(u.QuadPart / 10000000ULL) - 11644473600LL;
}

/* ---------- Registre ---------- */

/* Valeur texte d'une clé, en UTF-8, ou NULL. */
static char *reg_string(HKEY key, const wchar_t *name)
{
    DWORD type = 0, bytes = 0;
    if (RegQueryValueExW(key, name, NULL, &type, NULL, &bytes) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || bytes == 0) {
        return NULL;
    }
    wchar_t *buf = calloc(bytes / sizeof(wchar_t) + 1, sizeof(wchar_t));
    if (buf == NULL) {
        return NULL;
    }
    char *s = NULL;
    if (RegQueryValueExW(key, name, NULL, NULL, (BYTE *)buf, &bytes) == ERROR_SUCCESS) {
        if (type == REG_EXPAND_SZ) {
            wchar_t expanded[MAX_PATH * 4];
            if (ExpandEnvironmentStringsW(buf, expanded, (DWORD)(sizeof expanded / sizeof expanded[0])) > 0) {
                s = utf16_to_utf8(expanded);
            }
        } else {
            s = utf16_to_utf8(buf);
        }
    }
    free(buf);
    /* Une valeur vide équivaut à une valeur absente. */
    if (s != NULL && s[0] == '\0') {
        free(s);
        s = NULL;
    }
    return s;
}

static bool reg_dword(HKEY key, const wchar_t *name, DWORD *out)
{
    DWORD type = 0, bytes = sizeof *out;
    return RegQueryValueExW(key, name, NULL, &type, (BYTE *)out, &bytes) == ERROR_SUCCESS && type == REG_DWORD;
}

/* « 20260101 » → secondes Unix (minuit UTC), 0 si illisible. */
static int64_t parse_install_date(const char *s)
{
    int y, m, d;
    if (s == NULL || strlen(s) != 8 || sscanf(s, "%4d%2d%2d", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 ||
        d > 31) {
        return 0;
    }
    SYSTEMTIME st = {0};
    st.wYear = (WORD)y;
    st.wMonth = (WORD)m;
    st.wDay = (WORD)d;
    FILETIME ft;
    return SystemTimeToFileTime(&st, &ft) ? filetime_to_unix(ft) : 0;
}

/* Heuristique de la tranche 1 pour les runtimes et pilotes (F1.6, à préciser). */
static bool looks_like_system_component(const char *name)
{
    static const char *const words[] = {
        "visual c++", "redistributable", ".net", "runtime", "driver", "pilote", "windows sdk",
    };
    char folded[256];
    kd_fold(name, folded, sizeof folded);
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (strstr(folded, words[i]) != NULL) {
            return true;
        }
    }
    return false;
}

static kd_status read_uninstall_key(HKEY root, REGSAM view, const char *prefix, kd_app_list *out)
{
    static const wchar_t *const path = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    HKEY uninstall;
    if (RegOpenKeyExW(root, path, 0, KEY_READ | view, &uninstall) != ERROR_SUCCESS) {
        return KD_OK; /* clé absente : rien à lister */
    }
    kd_status status = KD_OK;
    wchar_t sub[256];
    for (DWORD i = 0; status == KD_OK; i++) {
        DWORD len = (DWORD)(sizeof sub / sizeof sub[0]);
        LONG r = RegEnumKeyExW(uninstall, i, sub, &len, NULL, NULL, NULL, NULL);
        if (r == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (r != ERROR_SUCCESS) {
            continue;
        }
        HKEY key;
        if (RegOpenKeyExW(uninstall, sub, 0, KEY_READ | view, &key) != ERROR_SUCCESS) {
            continue;
        }

        DWORD system_component = 0;
        char *release_type = reg_string(key, L"ReleaseType");
        char *parent = reg_string(key, L"ParentKeyName");
        bool skip = (reg_dword(key, L"SystemComponent", &system_component) && system_component == 1) ||
                    parent != NULL ||
                    (release_type != NULL && (strcmp(release_type, "Update") == 0 ||
                                              strcmp(release_type, "Hotfix") == 0 ||
                                              strcmp(release_type, "Security Update") == 0));
        free(release_type);
        free(parent);

        kd_app app = {0};
        app.name = skip ? NULL : reg_string(key, L"DisplayName");
        if (app.name != NULL) {
            app.source = KD_SOURCE_WINDOWS;
            app.publisher = reg_string(key, L"Publisher");
            app.version = reg_string(key, L"DisplayVersion");
            app.location = reg_string(key, L"InstallLocation");
            app.icon = reg_string(key, L"DisplayIcon");
            app.uninstaller = reg_string(key, L"UninstallString");
            DWORD msi = 0;
            /* Paquet MSI : la sous-clé est le code produit {GUID}. */
            if (reg_dword(key, L"WindowsInstaller", &msi) && msi == 1 && sub[0] == L'{') {
                app.msi_product = utf16_to_utf8(sub);
            }
            char *date = reg_string(key, L"InstallDate");
            app.install_date = parse_install_date(date);
            free(date);
            DWORD kb = 0;
            app.declared_size = reg_dword(key, L"EstimatedSize", &kb) && kb > 0 ? (int64_t)kb * 1024 : -1;
            app.is_system = looks_like_system_component(app.name);
            /* Les chemins d'installation finissent parfois par une barre ou
             * sont entourés de guillemets : on les nettoie. */
            if (app.location != NULL) {
                size_t n = strlen(app.location);
                if (n >= 2 && app.location[0] == '"' && app.location[n - 1] == '"') {
                    memmove(app.location, app.location + 1, n - 2);
                    app.location[n - 2] = '\0';
                    n -= 2;
                }
                while (n > 3 && (app.location[n - 1] == '\\' || app.location[n - 1] == '/')) {
                    app.location[--n] = '\0';
                }
                /* Dossier disparu : on ne mesure pas un chemin inexistant. */
                wchar_t *w = utf8_to_utf16(app.location);
                DWORD attrs = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
                free(w);
                if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                    free(app.location);
                    app.location = NULL;
                }
            }
            char *sub8 = utf16_to_utf8(sub);
            size_t idn = strlen(prefix) + (sub8 ? strlen(sub8) : 0) + 2;
            app.id = malloc(idn);
            if (app.id != NULL) {
                snprintf(app.id, idn, "%s\\%s", prefix, sub8 ? sub8 : "");
            }
            free(sub8);
            if (app.id == NULL) {
                kd_app_clear(&app);
                status = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
            } else {
                status = kd_app_list_push(out, &app);
                if (status != KD_OK) {
                    kd_app_clear(&app);
                }
            }
        }
        RegCloseKey(key);
    }
    RegCloseKey(uninstall);
    return status;
}

kd_status kd_sys_inventory(kd_app_list *out)
{
    kd_status st = read_uninstall_key(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, "HKLM64", out);
    if (st == KD_OK) {
        st = read_uninstall_key(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, "HKLM32", out);
    }
    if (st == KD_OK) {
        st = read_uninstall_key(HKEY_CURRENT_USER, 0, "HKCU", out);
    }
    return st;
}

/* ---------- Tailles (F1.5, F5.5) ---------- */

/* Parcourt `dir` (chemin long \\?\...) sans jamais suivre un point de reparse
 * (lien symbolique ou jonction). */
static kd_status walk(const wchar_t *dir, int64_t *total, int64_t *count, const volatile int *cancel)
{
    size_t n = wcslen(dir);
    wchar_t *pattern = malloc((n + 3) * sizeof *pattern);
    if (pattern == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    swprintf(pattern, n + 3, L"%ls\\*", dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pattern, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL,
                                FIND_FIRST_EX_LARGE_FETCH);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) {
        return KD_OK; /* dossier illisible : compté comme vide */
    }
    kd_status status = KD_OK;
    do {
        if (cancel != NULL && *cancel) {
            status = kd_fail(KD_ERR_CANCELLED, "mesure annulée");
            break;
        }
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            continue; /* jamais suivi, jamais compté */
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            size_t len = n + wcslen(fd.cFileName) + 2;
            wchar_t *child = malloc(len * sizeof *child);
            if (child == NULL) {
                status = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
                break;
            }
            swprintf(child, len, L"%ls\\%ls", dir, fd.cFileName);
            status = walk(child, total, count, cancel);
            free(child);
        } else {
            *total += ((int64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            (*count)++;
        }
    } while (status == KD_OK && FindNextFileW(h, &fd));
    FindClose(h);
    return status;
}

/* Chemin UTF-16 absolu préfixé par \\?\ pour dépasser MAX_PATH. Le préfixe
 * n'accepte que des chemins absolus : le chemin est d'abord résolu. */
static wchar_t *long_path(const char *path)
{
    wchar_t *w = utf8_to_utf16(path);
    if (w == NULL) {
        return NULL;
    }
    DWORD needed = GetFullPathNameW(w, 0, NULL, NULL);
    wchar_t *full = needed ? malloc(needed * sizeof *full) : NULL;
    if (full == NULL || GetFullPathNameW(w, needed, full, NULL) == 0) {
        free(full);
        free(w);
        return NULL;
    }
    free(w);
    if (wcsncmp(full, L"\\\\?\\", 4) == 0) {
        return full; /* déjà préfixé */
    }
    /* Chemin réseau \\serveur\partage → \\?\UNC\serveur\partage */
    int unc = full[0] == L'\\' && full[1] == L'\\';
    size_t n = wcslen(full) + 8;
    wchar_t *l = malloc(n * sizeof *l);
    if (l != NULL) {
        if (unc) {
            swprintf(l, n, L"\\\\?\\UNC\\%ls", full + 2);
        } else {
            swprintf(l, n, L"\\\\?\\%ls", full);
        }
    }
    free(full);
    return l;
}

kd_status kd_sys_size(const char *path, int64_t *out, int64_t *files, const volatile int *cancel)
{
    wchar_t *w = long_path(path);
    if (w == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    DWORD attrs = GetFileAttributesW(w);
    kd_status status;
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        status = kd_fail(KD_ERR_IO, "chemin introuvable : %s", path);
    } else if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
        *out = 0; /* le dossier lui-même est un lien : on ne le suit pas */
        if (files != NULL) {
            *files = 0;
        }
        status = KD_OK;
    } else if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        WIN32_FILE_ATTRIBUTE_DATA data;
        status = GetFileAttributesExW(w, GetFileExInfoStandard, &data) ? KD_OK : kd_fail(KD_ERR_IO, "lecture de %s", path);
        if (status == KD_OK) {
            *out = ((int64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
            if (files != NULL) {
                *files = 1;
            }
        }
    } else {
        int64_t total = 0, count = 0;
        status = walk(w, &total, &count, cancel);
        if (status == KD_OK) {
            *out = total;
            if (files != NULL) {
                *files = count;
            }
        }
    }
    free(w);
    return status;
}

kd_status kd_sys_mtime(const char *path, int64_t *out)
{
    wchar_t *w = long_path(path);
    WIN32_FILE_ATTRIBUTE_DATA data;
    BOOL ok = w != NULL && GetFileAttributesExW(w, GetFileExInfoStandard, &data);
    free(w);
    if (!ok) {
        return kd_fail(KD_ERR_IO, "lecture de %s", path);
    }
    *out = filetime_to_unix(data.ftLastWriteTime);
    return KD_OK;
}

/* ---------- Icônes (F1.4) ---------- */

kd_status kd_sys_icon(const kd_app *app, int size, kd_image *out)
{
    if (app->icon == NULL) {
        return kd_fail(KD_ERR_NOT_FOUND, "pas d'icône");
    }
    /* DisplayIcon : « "C:\chemin\app.exe",0 » */
    char *spec = kd_strdup(app->icon);
    if (spec == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    int index = 0;
    char *comma = strrchr(spec, ',');
    if (comma != NULL && comma[1] != '\0' && strspn(comma + 1, "-0123456789 ") == strlen(comma + 1)) {
        index = atoi(comma + 1);
        *comma = '\0';
    }
    char *file = spec;
    size_t n = strlen(file);
    if (n >= 2 && file[0] == '"') {
        file++;
        n--;
        if (file[n - 1] == '"') {
            file[n - 1] = '\0';
        }
    }
    wchar_t *w = utf8_to_utf16(file);
    free(spec);
    if (w == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }

    HICON icon = NULL;
    UINT got = PrivateExtractIconsW(w, index, size, size, &icon, NULL, 1, 0);
    free(w);
    if (got == 0 || got == 0xFFFFFFFF || icon == NULL) {
        return kd_fail(KD_ERR_NOT_FOUND, "pas d'icône pour %s", app->name);
    }

    /* Dessin de l'icône dans un bitmap 32 bits BGRA, prémultiplié. */
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size; /* lignes de haut en bas */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    kd_status status = KD_OK;
    if (bmp == NULL || bits == NULL) {
        status = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    } else {
        HGDIOBJ old = SelectObject(dc, bmp);
        memset(bits, 0, (size_t)size * (size_t)size * 4);
        DrawIconEx(dc, 0, 0, icon, size, size, 0, NULL, DI_NORMAL);
        GdiFlush();
        SelectObject(dc, old);

        uint8_t *rgba = malloc((size_t)size * (size_t)size * 4);
        if (rgba == NULL) {
            status = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        } else {
            const uint8_t *src = bits;
            bool any_alpha = false;
            for (size_t i = 0; i < (size_t)size * (size_t)size; i++) {
                any_alpha |= src[i * 4 + 3] != 0;
            }
            for (size_t i = 0; i < (size_t)size * (size_t)size; i++) {
                rgba[i * 4 + 0] = src[i * 4 + 2];
                rgba[i * 4 + 1] = src[i * 4 + 1];
                rgba[i * 4 + 2] = src[i * 4 + 0];
                /* Les vieilles icônes sans canal alpha sont opaques. */
                rgba[i * 4 + 3] = any_alpha ? src[i * 4 + 3] : 255;
            }
            out->width = size;
            out->height = size;
            out->rgba = rgba;
        }
    }
    if (bmp != NULL) {
        DeleteObject(bmp);
    }
    if (dc != NULL) {
        DeleteDC(dc);
    }
    DestroyIcon(icon);
    return status;
}

/* ---------- Dossier de données (ADR-024) ---------- */

kd_status kd_sys_data_dir(char **out)
{
    /* Version portable : un fichier « kondo-portable » à côté de l'exécutable. */
    wchar_t exe[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(NULL, exe, (DWORD)(sizeof exe / sizeof exe[0]));
    if (n > 0 && n < sizeof exe / sizeof exe[0]) {
        wchar_t *slash = wcsrchr(exe, L'\\');
        if (slash != NULL) {
            *slash = L'\0';
            wchar_t marker[MAX_PATH * 4 + 32];
            swprintf(marker, sizeof marker / sizeof marker[0], L"%ls\\kondo-portable", exe);
            if (GetFileAttributesW(marker) != INVALID_FILE_ATTRIBUTES) {
                *out = utf16_to_utf8(exe);
                return *out ? KD_OK : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
            }
        }
    }

    const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
    if (local == NULL) {
        return kd_fail(KD_ERR_IO, "dossier LOCALAPPDATA introuvable");
    }
    wchar_t dir[MAX_PATH * 4];
    swprintf(dir, sizeof dir / sizeof dir[0], L"%ls\\Kondo", local);
    if (!CreateDirectoryW(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return kd_fail(KD_ERR_IO, "création du dossier de données impossible");
    }
    *out = utf16_to_utf8(dir);
    return *out ? KD_OK : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
}

/* ---------- Candidats aux restes (F3.1) ---------- */

typedef struct {
    kd_leftover_kind kind; /* KD_LEFTOVER_FILE : fichier ou dossier selon l'entrée */
    kd_leftover_role role;
    bool admin;
    bool hidden_only;      /* profil : seulement les entrées commençant par « . » */
    bool lnk_only;         /* bureau : seulement les raccourcis .lnk */
    bool weak;
} scan_opts;

/* Parcourt `root` (UTF-8) sur `depth` niveaux, sans suivre les points de reparse. */
static kd_status scan_root(kd_candidate_list *out, const char *root, int depth, const char *parent,
                           const scan_opts *o, const volatile int *cancel)
{
    wchar_t *w = utf8_to_utf16(root);
    if (w == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    size_t n = wcslen(w);
    wchar_t *pattern = malloc((n + 3) * sizeof *pattern);
    if (pattern == NULL) {
        free(w);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    swprintf(pattern, n + 3, L"%ls\\*", w);
    free(w);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pattern, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, 0);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) {
        return KD_OK; /* absent ou illisible */
    }
    kd_status st = KD_OK;
    do {
        if (cancel != NULL && *cancel) {
            st = kd_fail(KD_ERR_CANCELLED, "analyse annulée");
            break;
        }
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            continue; /* lien ou jonction : jamais proposé ni suivi (F5.5) */
        }
        if (o->hidden_only && fd.cFileName[0] != L'.') {
            continue;
        }
        char *name8 = utf16_to_utf8(fd.cFileName);
        if (name8 == NULL) {
            st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
            break;
        }
        bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        size_t len = strlen(name8);
        bool is_lnk = !is_dir && len > 4 && _stricmp(name8 + len - 4, ".lnk") == 0;
        if (o->lnk_only && !is_lnk) {
            free(name8);
            continue;
        }
        size_t pn = strlen(root) + len + 2;
        char *path = malloc(pn);
        if (path == NULL) {
            free(name8);
            st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
            break;
        }
        snprintf(path, pn, "%s\\%s", root, name8);
        char *compared = kd_strdup(name8);
        if (compared != NULL && is_lnk) {
            compared[len - 4] = '\0';
        }
        kd_leftover_kind kind = o->kind;
        if (kind == KD_LEFTOVER_FILE) {
            kind = is_dir ? KD_LEFTOVER_DIR : KD_LEFTOVER_FILE;
        } else if (kind == KD_LEFTOVER_SHORTCUT && is_dir) {
            kind = KD_LEFTOVER_DIR; /* dossier du menu Démarrer */
        }
        st = compared ? kd_candidate_add(out, kind, o->role, path, compared, parent)
                      : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        if (st == KD_OK) {
            out->items[out->count - 1].needs_admin = o->admin;
            out->items[out->count - 1].weak = o->weak;
            if (depth > 1 && is_dir) {
                scan_opts sub = *o;
                sub.hidden_only = false;
                st = scan_root(out, path, depth - 1, name8, &sub, cancel);
            }
        }
        free(compared);
        free(path);
        free(name8);
    } while (st == KD_OK && FindNextFileW(h, &fd));
    FindClose(h);
    return st;
}

static char *env_utf8(const wchar_t *name)
{
    const wchar_t *v = _wgetenv(name);
    return v ? utf16_to_utf8(v) : NULL;
}

/* Clés du registre sous `path` (racine `root`), sur `depth` niveaux. */
static kd_status scan_registry(kd_candidate_list *out, HKEY root, const char *root_name, REGSAM view,
                               const wchar_t *path, const char *path8, int depth, const char *parent, bool admin)
{
    HKEY key;
    if (RegOpenKeyExW(root, path, 0, KEY_READ | view, &key) != ERROR_SUCCESS) {
        return KD_OK;
    }
    kd_status st = KD_OK;
    wchar_t sub[256];
    for (DWORD i = 0; st == KD_OK; i++) {
        DWORD len = (DWORD)(sizeof sub / sizeof sub[0]);
        LONG r = RegEnumKeyExW(key, i, sub, &len, NULL, NULL, NULL, NULL);
        if (r == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (r != ERROR_SUCCESS) {
            continue;
        }
        char *sub8 = utf16_to_utf8(sub);
        if (sub8 == NULL) {
            st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
            break;
        }
        size_t n = strlen(root_name) + strlen(path8) + strlen(sub8) + 3;
        char *location = malloc(n);
        size_t wn = wcslen(path) + wcslen(sub) + 2;
        wchar_t *child = malloc(wn * sizeof *child);
        char *child8 = malloc(strlen(path8) + strlen(sub8) + 2);
        if (location == NULL || child == NULL || child8 == NULL) {
            st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        } else {
            snprintf(location, n, "%s\\%s\\%s", root_name, path8, sub8);
            swprintf(child, wn, L"%ls\\%ls", path, sub);
            sprintf(child8, "%s\\%s", path8, sub8);
            st = kd_candidate_add(out, KD_LEFTOVER_REGISTRY, KD_ROLE_REGISTRY, location, sub8, parent);
            if (st == KD_OK) {
                out->items[out->count - 1].needs_admin = admin;
                if (depth > 1) {
                    st = scan_registry(out, root, root_name, view, child, child8, depth - 1, sub8, admin);
                }
            }
        }
        free(location);
        free(child);
        free(child8);
        free(sub8);
    }
    RegCloseKey(key);
    return st;
}

/* Services Windows, avec le programme qu'ils lancent. */
static kd_status scan_services(kd_candidate_list *out)
{
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (scm == NULL) {
        return KD_OK;
    }
    DWORD needed = 0, count = 0, resume = 0;
    EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, NULL, 0, &needed, &count,
                          &resume, NULL);
    BYTE *buf = needed ? malloc(needed) : NULL;
    kd_status st = KD_OK;
    resume = 0;
    if (buf != NULL && EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, buf, needed,
                                             &needed, &count, &resume, NULL)) {
        ENUM_SERVICE_STATUS_PROCESSW *services = (ENUM_SERVICE_STATUS_PROCESSW *)buf;
        for (DWORD i = 0; st == KD_OK && i < count; i++) {
            char *name = utf16_to_utf8(services[i].lpServiceName);
            char *display = utf16_to_utf8(services[i].lpDisplayName);
            if (name != NULL && display != NULL) {
                st = kd_candidate_add(out, KD_LEFTOVER_SERVICE, KD_ROLE_SERVICE, name, display, NULL);
                if (st == KD_OK) {
                    kd_candidate *c = &out->items[out->count - 1];
                    c->needs_admin = true;
                    SC_HANDLE svc = OpenServiceW(scm, services[i].lpServiceName, SERVICE_QUERY_CONFIG);
                    if (svc != NULL) {
                        DWORD cfg_needed = 0;
                        QueryServiceConfigW(svc, NULL, 0, &cfg_needed);
                        QUERY_SERVICE_CONFIGW *cfg = cfg_needed ? malloc(cfg_needed) : NULL;
                        if (cfg != NULL && QueryServiceConfigW(svc, cfg, cfg_needed, &cfg_needed) &&
                            cfg->lpBinaryPathName != NULL) {
                            c->target = utf16_to_utf8(cfg->lpBinaryPathName);
                        }
                        free(cfg);
                        CloseServiceHandle(svc);
                    }
                }
            }
            free(name);
            free(display);
        }
    }
    free(buf);
    CloseServiceHandle(scm);
    return st;
}

/* Découpe une ligne CSV de schtasks (champs entre guillemets). */
static size_t csv_fields(char *line, char **fields, size_t max)
{
    size_t n = 0;
    char *p = line;
    while (*p && n < max) {
        if (*p == '"') {
            p++;
            fields[n++] = p;
            char *q = strchr(p, '"');
            if (q == NULL) {
                break;
            }
            *q = '\0';
            p = q + 1;
            if (*p == ',') {
                p++;
            }
        } else {
            fields[n++] = p;
            char *q = strchr(p, ',');
            if (q == NULL) {
                break;
            }
            *q = '\0';
            p = q + 1;
        }
    }
    return n;
}

/* Tâches planifiées, lues avec « schtasks /query /fo csv /v /nh ». */
static kd_status scan_tasks(kd_candidate_list *out)
{
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE read_end = NULL, write_end = NULL;
    if (!CreatePipe(&read_end, &write_end, &sa, 0)) {
        return KD_OK;
    }
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = {0};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = write_end;
    si.hStdError = write_end;
    PROCESS_INFORMATION pi = {0};
    wchar_t cmd[] = L"schtasks.exe /query /fo csv /v /nh";
    BOOL started = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(write_end);
    if (!started) {
        CloseHandle(read_end);
        return KD_OK;
    }

    /* Lecture complète de la sortie (encodée dans la page de code OEM). */
    size_t cap = 1 << 16, len = 0;
    char *raw = malloc(cap);
    DWORD got = 0;
    while (raw != NULL && ReadFile(read_end, raw + len, (DWORD)(cap - len - 1), &got, NULL) && got > 0) {
        len += got;
        if (cap - len < 4096) {
            char *bigger = realloc(raw, cap * 2);
            if (bigger == NULL) {
                break;
            }
            raw = bigger;
            cap *= 2;
        }
    }
    CloseHandle(read_end);
    WaitForSingleObject(pi.hProcess, 15000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (raw == NULL) {
        return KD_OK;
    }
    raw[len] = '\0';
    int wn = MultiByteToWideChar(CP_OEMCP, 0, raw, (int)len, NULL, 0);
    wchar_t *wide = wn > 0 ? malloc(((size_t)wn + 1) * sizeof *wide) : NULL;
    if (wide != NULL) {
        MultiByteToWideChar(CP_OEMCP, 0, raw, (int)len, wide, wn);
        wide[wn] = L'\0';
    }
    free(raw);
    char *text = wide ? utf16_to_utf8(wide) : NULL;
    free(wide);
    if (text == NULL) {
        return KD_OK;
    }

    kd_status st = KD_OK;
    char *save = NULL;
    for (char *line = strtok_s(text, "\r\n", &save); st == KD_OK && line != NULL;
         line = strtok_s(NULL, "\r\n", &save)) {
        char *fields[32];
        size_t n = csv_fields(line, fields, 32);
        /* 1 : nom de la tâche (« \Dossier\Nom ») ; 8 : programme lancé. */
        if (n < 9 || fields[1][0] != '\\') {
            continue;
        }
        const char *last = strrchr(fields[1], '\\');
        const char *name = last ? last + 1 : fields[1];
        st = kd_candidate_add(out, KD_LEFTOVER_TASK, KD_ROLE_TASK, fields[1], name, NULL);
        if (st == KD_OK) {
            kd_candidate *c = &out->items[out->count - 1];
            c->needs_admin = true;
            c->target = kd_strdup(fields[8]);
        }
    }
    free(text);
    return st;
}

kd_status kd_sys_candidates(const kd_app *app, kd_candidate_list *out, const volatile int *cancel)
{
    kd_status st = KD_OK;

    /* Dossier d'installation et entrée de la liste des programmes. */
    if (app->location != NULL) {
        st = kd_candidate_add(out, KD_LEFTOVER_DIR, KD_ROLE_APP, app->location, app->name, NULL);
        if (st == KD_OK) {
            out->items[out->count - 1].owned = true;
            out->items[out->count - 1].needs_admin = true;
        }
    }
    if (st == KD_OK && app->id != NULL) {
        const char *sub = strchr(app->id, '\\');
        const char *prefix = NULL;
        if (strncmp(app->id, "HKLM64\\", 7) == 0) {
            prefix = "HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
        } else if (strncmp(app->id, "HKLM32\\", 7) == 0) {
            prefix = "HKLM\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
        } else if (strncmp(app->id, "HKCU\\", 5) == 0) {
            prefix = "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
        }
        if (prefix != NULL && sub != NULL) {
            char location[1024];
            snprintf(location, sizeof location, "%s%s", prefix, sub);
            st = kd_candidate_add(out, KD_LEFTOVER_REGISTRY, KD_ROLE_UNINSTALL, location, app->name, NULL);
            if (st == KD_OK) {
                out->items[out->count - 1].owned = true;
                out->items[out->count - 1].needs_admin = strncmp(app->id, "HKCU", 4) != 0;
            }
        }
    }

    char *appdata = env_utf8(L"APPDATA");
    char *local = env_utf8(L"LOCALAPPDATA");
    char *programdata = env_utf8(L"PROGRAMDATA");
    char *profile = env_utf8(L"USERPROFILE");
    char *pf = env_utf8(L"ProgramFiles");
    char *pf86 = env_utf8(L"ProgramFiles(x86)");
    char *pub = env_utf8(L"PUBLIC");
    char path[2048];

    struct {
        const char *base;
        const char *sub;
        int depth;
        scan_opts o;
    } roots[] = {
        {appdata, "", 2, {KD_LEFTOVER_FILE, KD_ROLE_DATA, false, false, false, false}},
        {local, "", 2, {KD_LEFTOVER_FILE, KD_ROLE_DATA, false, false, false, false}},
        {local, "\\Programs", 1, {KD_LEFTOVER_FILE, KD_ROLE_APP, false, false, false, false}},
        {programdata, "", 2, {KD_LEFTOVER_FILE, KD_ROLE_DATA, true, false, false, false}},
        {pf, "", 2, {KD_LEFTOVER_FILE, KD_ROLE_APP, true, false, false, false}},
        {pf86, "", 2, {KD_LEFTOVER_FILE, KD_ROLE_APP, true, false, false, false}},
        {profile, "", 1, {KD_LEFTOVER_FILE, KD_ROLE_DATA, false, true, false, true}},
        {profile, "\\Documents\\My Games", 1, {KD_LEFTOVER_FILE, KD_ROLE_DATA, false, false, false, false}},
        {profile, "\\Saved Games", 1, {KD_LEFTOVER_FILE, KD_ROLE_DATA, false, false, false, false}},
        {appdata, "\\Microsoft\\Windows\\Start Menu\\Programs", 2,
         {KD_LEFTOVER_SHORTCUT, KD_ROLE_SHORTCUT, false, false, false, false}},
        {programdata, "\\Microsoft\\Windows\\Start Menu\\Programs", 2,
         {KD_LEFTOVER_SHORTCUT, KD_ROLE_SHORTCUT, true, false, false, false}},
        {profile, "\\Desktop", 1, {KD_LEFTOVER_SHORTCUT, KD_ROLE_SHORTCUT, false, false, true, false}},
        {pub, "\\Desktop", 1, {KD_LEFTOVER_SHORTCUT, KD_ROLE_SHORTCUT, true, false, true, false}},
    };
    for (size_t i = 0; st == KD_OK && i < sizeof roots / sizeof roots[0]; i++) {
        if (roots[i].base == NULL) {
            continue;
        }
        snprintf(path, sizeof path, "%s%s", roots[i].base, roots[i].sub);
        /* Le parent d'un élément du premier niveau est le dossier racine :
         * « My Games », « Saved Games » signalent des données personnelles. */
        const char *parent = roots[i].sub[0] ? strrchr(roots[i].sub, '\\') + 1 : NULL;
        st = scan_root(out, path, roots[i].depth, parent, &roots[i].o, cancel);
    }
    free(appdata);
    free(local);
    free(programdata);
    free(profile);
    free(pf);
    free(pf86);
    free(pub);

    if (st == KD_OK) {
        st = scan_registry(out, HKEY_CURRENT_USER, "HKCU", 0, L"Software", "Software", 2, NULL, false);
    }
    if (st == KD_OK) {
        st = scan_registry(out, HKEY_LOCAL_MACHINE, "HKLM", KEY_WOW64_64KEY, L"SOFTWARE", "SOFTWARE", 2, NULL, true);
    }
    if (st == KD_OK) {
        st = scan_registry(out, HKEY_LOCAL_MACHINE, "HKLM", KEY_WOW64_64KEY, L"SOFTWARE\\WOW6432Node",
                           "SOFTWARE\\WOW6432Node", 2, NULL, true);
    }
    if (st == KD_OK && !(cancel && *cancel)) {
        st = scan_services(out);
    }
    if (st == KD_OK && !(cancel && *cancel)) {
        st = scan_tasks(out);
    }
    return st;
}

/* ---------- Plan (ADR-030) : signature des désinstalleurs (F5.4) ---------- */

/* Chemin de l'exécutable d'une commande « "C:\x\uninstall.exe" /S ». */
static char *command_exe(const char *cmd)
{
    if (cmd == NULL) {
        return NULL;
    }
    const char *start = cmd, *end;
    if (*start == '"') {
        start++;
        end = strchr(start, '"');
    } else {
        /* Sans guillemets : jusqu'à « .exe » (les chemins peuvent contenir des espaces). */
        const char *p = start;
        end = NULL;
        for (; *p; p++) {
            if (_strnicmp(p, ".exe", 4) == 0) {
                end = p + 4;
                break;
            }
        }
    }
    if (end == NULL) {
        end = start + strlen(start);
    }
    size_t n = (size_t)(end - start);
    char *exe = malloc(n + 1);
    if (exe != NULL) {
        memcpy(exe, start, n);
        exe[n] = '\0';
    }
    return exe;
}

/* Vérifie la signature Authenticode de `file` ; renvoie le nom du signataire
 * (à libérer) si elle est valide, NULL sinon. Sans vérification de
 * révocation en ligne : Kondo n'accède pas au réseau (ADR-014). */
static char *verified_signer(const wchar_t *file)
{
    WINTRUST_FILE_INFO fi = {0};
    fi.cbStruct = sizeof fi;
    fi.pcwszFilePath = file;
    WINTRUST_DATA wd = {0};
    wd.cbStruct = sizeof wd;
    wd.dwUIChoice = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &fi;
    wd.dwStateAction = WTD_STATEACTION_VERIFY;
    wd.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    LONG r = WinVerifyTrust(NULL, &action, &wd);
    char *name = NULL;
    if (r == ERROR_SUCCESS) {
        CRYPT_PROVIDER_DATA *prov = WTHelperProvDataFromStateData(wd.hWVTStateData);
        CRYPT_PROVIDER_SGNR *sgnr = prov ? WTHelperGetProvSignerFromChain(prov, 0, FALSE, 0) : NULL;
        CRYPT_PROVIDER_CERT *cert = sgnr ? WTHelperGetProvCertFromChain(sgnr, 0) : NULL;
        if (cert != NULL && cert->pCert != NULL) {
            wchar_t buf[512];
            if (CertGetNameStringW(cert->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, buf,
                                   (DWORD)(sizeof buf / sizeof buf[0])) > 1) {
                name = utf16_to_utf8(buf);
            }
        }
    }
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(NULL, &action, &wd);
    return name;
}

/* Signataire cohérent avec l'éditeur affiché : l'un contient le premier mot de l'autre. */
static bool signer_matches(const char *signer, const char *publisher)
{
    if (publisher == NULL) {
        return true; /* pas d'éditeur affiché : le signataire en tient lieu */
    }
    char s[512], p[512];
    kd_fold(signer, s, sizeof s);
    kd_fold(publisher, p, sizeof p);
    char first[128];
    size_t n = strcspn(p, " ,.");
    if (n == 0 || n >= sizeof first) {
        return false;
    }
    memcpy(first, p, n);
    first[n] = '\0';
    return strstr(s, first) != NULL;
}

kd_trust kd_sys_uninstaller_trust(const kd_app *app, char **signer)
{
    *signer = NULL;
    if (app->uninstaller == NULL) {
        return KD_TRUST_NONE;
    }
    wchar_t file[MAX_PATH * 4] = L"";
    if (app->msi_product != NULL) {
        /* Paquet MSI : on vérifie le paquet enregistré par Windows Installer,
         * pas MsiExec (F5.4). */
        wchar_t *product = utf8_to_utf16(app->msi_product);
        DWORD len = (DWORD)(sizeof file / sizeof file[0]);
        if (product == NULL || MsiGetProductInfoW(product, INSTALLPROPERTY_LOCALPACKAGE, file, &len) != ERROR_SUCCESS) {
            file[0] = L'\0';
        }
        free(product);
    } else {
        char *exe = command_exe(app->uninstaller);
        wchar_t *w = utf8_to_utf16(exe);
        if (w != NULL) {
            ExpandEnvironmentStringsW(w, file, (DWORD)(sizeof file / sizeof file[0]));
        }
        free(w);
        free(exe);
    }
    if (file[0] == L'\0' || GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES) {
        return KD_TRUST_UNSIGNED; /* introuvable : rien à vérifier, donc non vérifié */
    }
    char *name = verified_signer(file);
    if (name == NULL) {
        return KD_TRUST_UNSIGNED;
    }
    *signer = name;
    return signer_matches(name, app->publisher) ? KD_TRUST_SIGNED : KD_TRUST_MISMATCH;
}

bool kd_sys_path_needs_admin(const char *path)
{
    (void)path;
    return false; /* sous Windows, décidé par l'emplacement lors de l'analyse */
}

/* ======================================================================
 * Exécution (F4, F5.5, ADR-030)
 * ====================================================================== */

kd_status kd_sys_make_dir(const char *path)
{
    wchar_t *w = utf8_to_utf16(path);
    BOOL ok = w != NULL && (CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
    free(w);
    return ok ? KD_OK : kd_fail(KD_ERR_IO, "création de %s impossible", path);
}

bool kd_sys_path_exists(const char *path)
{
    wchar_t *w = long_path(path);
    bool exists = w != NULL && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
    free(w);
    return exists;
}

kd_status kd_sys_copy_file(const char *src, const char *dst)
{
    wchar_t *s = long_path(src), *d = long_path(dst);
    BOOL ok = s != NULL && d != NULL && CopyFileW(s, d, FALSE);
    free(s);
    free(d);
    return ok ? KD_OK : kd_fail(KD_ERR_IO, "sauvegarde de %s impossible", src);
}

/* Lance une commande (sans fenêtre), sortie éventuellement redirigée vers
 * `out_file`, et attend sa fin. Renvoie le code de sortie, -1 en cas d'échec. */
static long run_command(const wchar_t *cmdline, const char *out_file)
{
    wchar_t *cmd = _wcsdup(cmdline);
    if (cmd == NULL) {
        return -1;
    }
    STARTUPINFOW si = {0};
    si.cb = sizeof si;
    HANDLE out = INVALID_HANDLE_VALUE;
    if (out_file != NULL) {
        SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
        wchar_t *w = utf8_to_utf16(out_file);
        out = w ? CreateFileW(w, GENERIC_WRITE, 0, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
                : INVALID_HANDLE_VALUE;
        free(w);
        if (out == INVALID_HANDLE_VALUE) {
            free(cmd);
            return -1;
        }
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = out;
        si.hStdError = out;
    }
    PROCESS_INFORMATION pi = {0};
    BOOL started = CreateProcessW(NULL, cmd, NULL, NULL, out_file != NULL, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    free(cmd);
    long code = -1;
    if (started) {
        WaitForSingleObject(pi.hProcess, 120000);
        DWORD exit_code = 0;
        if (GetExitCodeProcess(pi.hProcess, &exit_code)) {
            code = (long)exit_code;
        }
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    if (out != INVALID_HANDLE_VALUE) {
        CloseHandle(out);
    }
    return code;
}

/* ---------- Suppression sans suivre les liens (F5.5) ---------- */

/* La suppression se fait uniquement par descripteurs : le parent est ouvert
 * une fois et son chemin réel vérifié sur ce descripteur ; chaque élément est
 * ensuite ouvert relativement à son parent déjà ouvert (NtCreateFile), sans
 * suivre les points de reparse, et supprimé par son propre descripteur. Un
 * dossier remplacé entre-temps par une jonction n'est donc jamais traversé :
 * c'est la jonction elle-même qui est supprimée. */

#ifndef FILE_OPEN
#define FILE_OPEN 0x00000001
#endif
#ifndef FILE_OPEN_REPARSE_POINT
#define FILE_OPEN_REPARSE_POINT 0x00200000
#endif
#ifndef FILE_OPEN_FOR_BACKUP_INTENT
#define FILE_OPEN_FOR_BACKUP_INTENT 0x00004000
#endif
#ifndef FILE_SYNCHRONOUS_IO_NONALERT
#define FILE_SYNCHRONOUS_IO_NONALERT 0x00000020
#endif
#ifndef OBJ_CASE_INSENSITIVE
#define OBJ_CASE_INSENSITIVE 0x00000040
#endif

typedef struct {
    DWORD Flags;
} kd_disposition_ex;
#define KD_FILE_DISPOSITION_INFO_EX ((FILE_INFO_BY_HANDLE_CLASS)21)
#define KD_DISPOSITION_DELETE 0x1
#define KD_DISPOSITION_POSIX 0x2
#define KD_DISPOSITION_IGNORE_READONLY 0x10

typedef struct {
    const kd_op *op;
    kd_report_fn report;
    void *user;
    const volatile int *cancel;
    int64_t pending;
} delete_ctx;

static void flush(delete_ctx *ctx, bool force)
{
    if (ctx->report != NULL && ctx->pending > 0 && (force || ctx->pending >= 8 * 1024 * 1024)) {
        ctx->report(ctx->op, "progress", NULL, ctx->pending, ctx->user);
        ctx->pending = 0;
    }
}

/* Ouvre `name` (n caractères) dans le dossier `parent`, sans suivre un point de reparse. */
static HANDLE open_relative(HANDLE parent, const wchar_t *name, size_t n, ACCESS_MASK access)
{
    UNICODE_STRING us;
    us.Buffer = (PWSTR)name;
    us.Length = (USHORT)(n * sizeof(wchar_t));
    us.MaximumLength = us.Length;
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &us, OBJ_CASE_INSENSITIVE, parent, NULL);
    IO_STATUS_BLOCK iosb;
    HANDLE h = NULL;
    NTSTATUS status = NtCreateFile(&h, access | SYNCHRONIZE, &oa, &iosb, NULL, 0,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
                                   FILE_OPEN_REPARSE_POINT | FILE_OPEN_FOR_BACKUP_INTENT | FILE_SYNCHRONOUS_IO_NONALERT,
                                   NULL, 0);
    return status >= 0 ? h : NULL;
}

/* Supprime l'élément ouvert par `h` (le lien lui-même s'il en est un). */
static bool delete_by_handle(HANDLE h, DWORD attrs)
{
    kd_disposition_ex ex = {KD_DISPOSITION_DELETE | KD_DISPOSITION_POSIX | KD_DISPOSITION_IGNORE_READONLY};
    if (SetFileInformationByHandle(h, KD_FILE_DISPOSITION_INFO_EX, &ex, sizeof ex)) {
        return true;
    }
    /* Systèmes de fichiers sans sémantique POSIX (FAT…) : suppression classique. */
    if (attrs & FILE_ATTRIBUTE_READONLY) {
        FILE_BASIC_INFO basic = {0};
        if (GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof basic)) {
            basic.FileAttributes = (attrs & ~FILE_ATTRIBUTE_READONLY) ? (attrs & ~FILE_ATTRIBUTE_READONLY)
                                                                       : FILE_ATTRIBUTE_NORMAL;
            SetFileInformationByHandle(h, FileBasicInfo, &basic, sizeof basic);
        }
    }
    FILE_DISPOSITION_INFO disp = {TRUE};
    return SetFileInformationByHandle(h, FileDispositionInfo, &disp, sizeof disp) != 0;
}

static kd_status delete_at(HANDLE parent, const wchar_t *name, size_t n, delete_ctx *ctx, int depth);

/* Vide le dossier ouvert `dir`, entrée par entrée, relativement à lui-même. */
static kd_status empty_dir(HANDLE dir, delete_ctx *ctx, int depth)
{
    BYTE *buf = malloc(64 * 1024);
    if (buf == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    kd_status st = KD_OK;
    FILE_INFO_BY_HANDLE_CLASS cls = FileIdBothDirectoryRestartInfo;
    while (st == KD_OK) {
        if (!GetFileInformationByHandleEx(dir, cls, buf, 64 * 1024)) {
            if (GetLastError() != ERROR_NO_MORE_FILES) {
                st = kd_fail(KD_ERR_IO, "lecture d'un dossier impossible (erreur %lu)", GetLastError());
            }
            break;
        }
        cls = FileIdBothDirectoryInfo;
        FILE_ID_BOTH_DIR_INFO *e = (FILE_ID_BOTH_DIR_INFO *)buf;
        for (;;) {
            size_t len = e->FileNameLength / sizeof(wchar_t);
            bool dot = (len == 1 && e->FileName[0] == L'.') ||
                       (len == 2 && e->FileName[0] == L'.' && e->FileName[1] == L'.');
            if (!dot) {
                st = delete_at(dir, e->FileName, len, ctx, depth + 1);
                if (st != KD_OK) {
                    break;
                }
            }
            if (e->NextEntryOffset == 0) {
                break;
            }
            e = (FILE_ID_BOTH_DIR_INFO *)((BYTE *)e + e->NextEntryOffset);
        }
    }
    free(buf);
    return st;
}

static kd_status delete_at(HANDLE parent, const wchar_t *name, size_t n, delete_ctx *ctx, int depth)
{
    if (ctx->cancel != NULL && *ctx->cancel) {
        return kd_fail(KD_ERR_CANCELLED, "lot arrêté");
    }
    if (depth > 256) {
        return kd_fail(KD_ERR_REFUSED, "arborescence trop profonde");
    }
    HANDLE h = open_relative(parent, name, n,
                             DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | FILE_LIST_DIRECTORY);
    if (h == NULL) {
        /* Fichier en cours d'utilisation par exemple : sans droit de lecture du contenu. */
        h = open_relative(parent, name, n, DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES);
    }
    if (h == NULL) {
        return kd_fail(KD_ERR_IO, "ouverture d'un élément impossible");
    }
    FILE_ATTRIBUTE_TAG_INFO tag = {0};
    FILE_STANDARD_INFO std = {0};
    kd_status st = KD_OK;
    if (!GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof tag)) {
        st = kd_fail(KD_ERR_IO, "lecture des attributs impossible");
    } else if (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        /* Lien ou jonction : supprimé lui-même, jamais sa cible. */
        if (!delete_by_handle(h, tag.FileAttributes)) {
            st = kd_fail(KD_ERR_IO, "suppression d'un lien impossible (erreur %lu)", GetLastError());
        }
    } else if (tag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        st = empty_dir(h, ctx, depth);
        if (st == KD_OK && !delete_by_handle(h, tag.FileAttributes)) {
            st = kd_fail(KD_ERR_IO, "suppression d'un dossier impossible (erreur %lu)", GetLastError());
        }
    } else {
        GetFileInformationByHandleEx(h, FileStandardInfo, &std, sizeof std);
        if (!delete_by_handle(h, tag.FileAttributes)) {
            st = kd_fail(KD_ERR_IO, "suppression d'un fichier impossible (erreur %lu)", GetLastError());
        } else {
            ctx->pending += std.AllocationSize.QuadPart;
            flush(ctx, false);
        }
    }
    CloseHandle(h);
    return st;
}

/* Chemin réel d'un dossier ouvert, sans préfixe \\?\ (UTF-8, à libérer). */
static char *real_path_of(HANDLE h)
{
    wchar_t buf[MAX_PATH * 8];
    DWORD n = GetFinalPathNameByHandleW(h, buf, (DWORD)(sizeof buf / sizeof buf[0]), VOLUME_NAME_DOS);
    if (n == 0 || n >= sizeof buf / sizeof buf[0]) {
        return NULL;
    }
    const wchar_t *p = buf;
    if (wcsncmp(p, L"\\\\?\\UNC\\", 8) == 0) {
        p += 6; /* « \\?\UNC\serveur » → « \\serveur » */
        buf[6] = L'\\';
    } else if (wcsncmp(p, L"\\\\?\\", 4) == 0) {
        p += 4;
    }
    return utf16_to_utf8(p);
}

kd_status kd_sys_delete_path(const char *path, const kd_op *op, kd_report_fn report, void *user,
                             const volatile int *cancel)
{
    if (path == NULL || !((path[0] && path[1] == ':' && (path[2] == '\\' || path[2] == '/')) ||
                          (path[0] == '\\' && path[1] == '\\'))) {
        return kd_fail(KD_ERR_REFUSED, "chemin non absolu refusé : %s", path ? path : "(nul)");
    }
    char *parent = kd_strdup(path);
    if (parent == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    size_t n = strlen(parent);
    while (n > 3 && (parent[n - 1] == '\\' || parent[n - 1] == '/')) {
        parent[--n] = '\0';
    }
    char *sep = strrchr(parent, '\\');
    char *sep2 = strrchr(parent, '/');
    if (sep2 > sep) {
        sep = sep2;
    }
    if (sep == NULL || sep[1] == '\0' || sep - parent < 2 || strcmp(sep + 1, ".") == 0 || strcmp(sep + 1, "..") == 0) {
        free(parent);
        return kd_fail(KD_ERR_REFUSED, "chemin refusé : %s", path);
    }
    *sep = '\0';
    wchar_t *wname = utf8_to_utf16(sep + 1);

    /* Parent attendu, résolu sans tenir compte des liens. */
    wchar_t wfull[MAX_PATH * 8];
    wchar_t *wp = utf8_to_utf16(parent);
    DWORD fn = wp ? GetFullPathNameW(wp, (DWORD)(sizeof wfull / sizeof wfull[0]), wfull, NULL) : 0;
    free(wp);
    char *expected = fn ? utf16_to_utf8(wfull) : NULL;
    wchar_t *wparent = long_path(parent);
    free(parent);
    HANDLE hp = wparent ? CreateFileW(wparent, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                      FILE_FLAG_BACKUP_SEMANTICS, NULL)
                        : INVALID_HANDLE_VALUE;
    free(wparent);
    char *real = hp != INVALID_HANDLE_VALUE ? real_path_of(hp) : NULL;
    bool same = expected != NULL && real != NULL && _stricmp(expected, real) == 0;
    free(expected);
    free(real);
    kd_status st;
    if (hp == INVALID_HANDLE_VALUE || wname == NULL) {
        st = kd_sys_path_exists(path) ? kd_fail(KD_ERR_IO, "ouverture de %s impossible", path) : KD_OK;
    } else if (!same) {
        /* Un élément du chemin a été remplacé par un lien ou une jonction. */
        st = kd_fail(KD_ERR_REFUSED, "chemin réel différent du chemin prévu : %s", path);
    } else {
        delete_ctx ctx = {op, report, user, cancel, 0};
        st = delete_at(hp, wname, wcslen(wname), &ctx, 0);
        flush(&ctx, true);
    }
    if (hp != INVALID_HANDLE_VALUE) {
        CloseHandle(hp);
    }
    free(wname);
    return st;
}

/* ---------- Registre ---------- */

/* « HKLM\SOFTWARE\Éditeur » → racine et sous-clé (UTF-16, à libérer). */
static bool split_key(const char *key, HKEY *root, wchar_t **sub)
{
    if (strncmp(key, "HKLM\\", 5) == 0) {
        *root = HKEY_LOCAL_MACHINE;
    } else if (strncmp(key, "HKCU\\", 5) == 0) {
        *root = HKEY_CURRENT_USER;
    } else {
        return false;
    }
    *sub = utf8_to_utf16(key + 5);
    return *sub != NULL;
}

kd_status kd_sys_backup_regkey(const char *key, const char *file)
{
    wchar_t *wkey = utf8_to_utf16(key), *wfile = utf8_to_utf16(file);
    kd_status st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    if (wkey != NULL && wfile != NULL) {
        wchar_t cmd[4096];
        swprintf(cmd, sizeof cmd / sizeof cmd[0], L"reg.exe export \"%ls\" \"%ls\" /y", wkey, wfile);
        st = run_command(cmd, NULL) == 0 ? KD_OK : kd_fail(KD_ERR_IO, "sauvegarde de la clé %s impossible", key);
    }
    free(wkey);
    free(wfile);
    return st;
}

kd_status kd_sys_delete_regkey(const char *key)
{
    HKEY root;
    wchar_t *sub = NULL;
    if (!split_key(key, &root, &sub)) {
        return kd_fail(KD_ERR_REFUSED, "clé refusée : %s", key);
    }
    wchar_t *last = wcsrchr(sub, L'\\');
    if (last == NULL) {
        free(sub);
        return kd_fail(KD_ERR_REFUSED, "clé de premier niveau refusée : %s", key);
    }
    *last = L'\0';
    HKEY parent;
    LONG r = RegOpenKeyExW(root, sub, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, &parent);
    if (r == ERROR_FILE_NOT_FOUND) {
        free(sub);
        return KD_OK;
    }
    if (r != ERROR_SUCCESS) {
        free(sub);
        return kd_fail(KD_ERR_IO, "ouverture de la clé %s impossible (erreur %ld)", key, r);
    }
    r = RegDeleteTreeW(parent, last + 1);
    if (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) {
        LONG r2 = RegDeleteKeyExW(parent, last + 1, KEY_WOW64_64KEY, 0);
        r = (r2 == ERROR_FILE_NOT_FOUND) ? ERROR_SUCCESS : r2;
    }
    RegCloseKey(parent);
    free(sub);
    return r == ERROR_SUCCESS ? KD_OK : kd_fail(KD_ERR_IO, "suppression de la clé %s impossible (erreur %ld)", key, r);
}

/* ---------- Services et tâches ---------- */

kd_status kd_sys_backup_service(const char *name, const char *file)
{
    char key[600];
    snprintf(key, sizeof key, "HKLM\\SYSTEM\\CurrentControlSet\\Services\\%s", name);
    return kd_sys_backup_regkey(key, file);
}

kd_status kd_sys_delete_service(const char *name)
{
    wchar_t *w = utf8_to_utf16(name);
    if (w == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE svc = scm ? OpenServiceW(scm, w, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE) : NULL;
    free(w);
    kd_status st = KD_OK;
    if (svc == NULL) {
        DWORD err = GetLastError();
        st = err == ERROR_SERVICE_DOES_NOT_EXIST ? KD_OK
                                                 : kd_fail(KD_ERR_IO, "ouverture du service %s impossible (erreur %lu)",
                                                           name, err);
    } else {
        SERVICE_STATUS status;
        ControlService(svc, SERVICE_CONTROL_STOP, &status);
        for (int i = 0; i < 60 && QueryServiceStatus(svc, &status) && status.dwCurrentState != SERVICE_STOPPED; i++) {
            Sleep(500);
        }
        if (!DeleteService(svc) && GetLastError() != ERROR_SERVICE_MARKED_FOR_DELETE) {
            st = kd_fail(KD_ERR_IO, "suppression du service %s impossible (erreur %lu)", name, GetLastError());
        }
        CloseServiceHandle(svc);
    }
    if (scm != NULL) {
        CloseServiceHandle(scm);
    }
    return st;
}

kd_status kd_sys_backup_task(const char *name, const char *file)
{
    wchar_t *w = utf8_to_utf16(name);
    if (w == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    wchar_t cmd[2048];
    swprintf(cmd, sizeof cmd / sizeof cmd[0], L"schtasks.exe /query /xml /tn \"%ls\"", w);
    free(w);
    return run_command(cmd, file) == 0 ? KD_OK : kd_fail(KD_ERR_IO, "sauvegarde de la tâche %s impossible", name);
}

kd_status kd_sys_delete_task(const char *name)
{
    wchar_t *w = utf8_to_utf16(name);
    if (w == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    wchar_t cmd[2048];
    swprintf(cmd, sizeof cmd / sizeof cmd[0], L"schtasks.exe /delete /tn \"%ls\" /f", w);
    free(w);
    return run_command(cmd, NULL) == 0 ? KD_OK : kd_fail(KD_ERR_IO, "suppression de la tâche %s impossible", name);
}

/* ---------- Propres à macOS ---------- */

kd_status kd_sys_delete_launchd(const char *plist)
{
    return kd_fail(KD_ERR_INVALID, "LaunchAgent sans objet sous Windows : %s", plist);
}

kd_status kd_sys_remove_dock(const char *app_path)
{
    return kd_fail(KD_ERR_INVALID, "Dock sans objet sous Windows : %s", app_path);
}

kd_status kd_sys_backup_dock(const char *dir)
{
    (void)dir;
    return KD_OK;
}

kd_status kd_sys_forget_receipt(const char *receipt)
{
    return kd_fail(KD_ERR_INVALID, "reçu de paquet sans objet sous Windows : %s", receipt);
}

/* ---------- Désinstalleurs officiels (F4.1, F5.4) ---------- */

static bool process_is_elevated(void)
{
    HANDLE token = NULL;
    TOKEN_ELEVATION elevation = {0};
    DWORD size = 0;
    bool elevated = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) &&
                    GetTokenInformation(token, TokenElevation, &elevation, sizeof elevation, &size) &&
                    elevation.TokenIsElevated;
    if (token != NULL) {
        CloseHandle(token);
    }
    return elevated;
}

kd_status kd_sys_run_uninstaller(const kd_app *app, const char *command, bool elevate, int timeout_min,
                                  const volatile int *cancel)
{
    (void)cancel; /* un désinstalleur lancé n'est jamais interrompu */
    /* MSI : Windows Installer avec le code produit, plutôt que la commande déclarée. */
    char msi[256];
    const char *cmd8 = command;
    if (app != NULL && app->msi_product != NULL) {
        snprintf(msi, sizeof msi, "msiexec.exe /x %s", app->msi_product);
        cmd8 = msi;
    }
    char *exe8 = command_exe(cmd8);
    const char *params8 = cmd8 + (cmd8[0] == '"' ? 1 : 0) + (exe8 ? strlen(exe8) : 0);
    if (*params8 == '"') {
        params8++;
    }
    while (*params8 == ' ') {
        params8++;
    }
    wchar_t *wexe_raw = utf8_to_utf16(exe8), *wparams = utf8_to_utf16(params8);
    free(exe8);
    wchar_t wexe[MAX_PATH * 4];
    if (wexe_raw == NULL || wparams == NULL ||
        ExpandEnvironmentStringsW(wexe_raw, wexe, (DWORD)(sizeof wexe / sizeof wexe[0])) == 0) {
        free(wexe_raw);
        free(wparams);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    free(wexe_raw);

    /* Le désinstalleur et tous les processus qu'il lance sont suivis dans un
     * job : il n'est terminé que lorsque le dernier s'est fermé (F4.1). */
    HANDLE job = CreateJobObjectW(NULL, NULL);
    HANDLE process = NULL;
    if (elevate && !process_is_elevated()) {
        /* Demande de droits séparée (désinstalleur non signé, F5.4). */
        SHELLEXECUTEINFOW sei = {0};
        sei.cbSize = sizeof sei;
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        sei.lpVerb = L"runas";
        sei.lpFile = wexe;
        sei.lpParameters = wparams;
        sei.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&sei)) {
            process = sei.hProcess;
        }
    } else {
        size_t n = wcslen(wexe) + wcslen(wparams) + 4;
        wchar_t *line = malloc(n * sizeof *line);
        STARTUPINFOW si = {0};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi = {0};
        if (line != NULL) {
            swprintf(line, n, L"\"%ls\" %ls", wexe, wparams);
            if (CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
                if (job != NULL) {
                    AssignProcessToJobObject(job, pi.hProcess);
                }
                ResumeThread(pi.hThread);
                CloseHandle(pi.hThread);
                process = pi.hProcess;
            }
        }
        free(line);
    }
    free(wparams);
    if (process == NULL) {
        if (job != NULL) {
            CloseHandle(job);
        }
        return kd_fail(KD_ERR_IO, "lancement du désinstalleur impossible (erreur %lu)", GetLastError());
    }
    if (job != NULL) {
        AssignProcessToJobObject(job, process); /* sans effet s'il y est déjà */
    }

    /* Attente : le processus, puis tous ceux du job ; 10 minutes par défaut. */
    const DWORD minutes = timeout_min > 0 ? (DWORD)timeout_min : 10;
    const DWORD limit_ms = minutes * 60 * 1000;
    DWORD waited = 0;
    WaitForSingleObject(process, limit_ms);
    DWORD exit_code = 0;
    GetExitCodeProcess(process, &exit_code);
    CloseHandle(process);
    kd_status st = KD_OK;
    while (job != NULL && waited < limit_ms) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info = {0};
        if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &info, sizeof info, NULL) ||
            info.ActiveProcesses == 0) {
            break;
        }
        Sleep(500);
        waited += 500;
    }
    if (waited >= limit_ms) {
        st = kd_fail(KD_ERR_IO, "le désinstalleur n'a pas fini au bout de %lu minutes", minutes);
    } else if (exit_code != 0 && exit_code != 3010 && exit_code != 1641 && exit_code != STILL_ACTIVE) {
        st = kd_fail(KD_ERR_IO, "le désinstalleur s'est terminé avec le code %lu", exit_code);
    }
    if (job != NULL) {
        CloseHandle(job);
    }
    return st;
}

/* ---------- Apps ouvertes (F4.6) ---------- */

typedef struct {
    DWORD *pids;
    size_t count;
} pid_list;

/* Processus dont l'exécutable est dans le dossier `location`. */
static pid_list processes_in(const char *location)
{
    pid_list list = {NULL, 0};
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return list;
    }
    size_t cap = 0;
    PROCESSENTRY32W pe = {0};
    pe.dwSize = sizeof pe;
    size_t n = strlen(location);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (h == NULL) {
            continue;
        }
        wchar_t image[MAX_PATH * 4];
        DWORD len = (DWORD)(sizeof image / sizeof image[0]);
        if (QueryFullProcessImageNameW(h, 0, image, &len)) {
            char *path = utf16_to_utf8(image);
            if (path != NULL && _strnicmp(path, location, n) == 0 && (path[n] == '\\' || path[n] == '/')) {
                if (list.count == cap) {
                    cap = cap ? cap * 2 : 8;
                    DWORD *more = realloc(list.pids, cap * sizeof *more);
                    if (more != NULL) {
                        list.pids = more;
                    }
                }
                if (list.count < cap) {
                    list.pids[list.count++] = pe.th32ProcessID;
                }
            }
            free(path);
        }
        CloseHandle(h);
    }
    CloseHandle(snap);
    return list;
}

static BOOL CALLBACK close_window(HWND hwnd, LPARAM data)
{
    const pid_list *list = (const pid_list *)data;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    for (size_t i = 0; i < list->count; i++) {
        if (list->pids[i] == pid && IsWindowVisible(hwnd)) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
    }
    return TRUE;
}

kd_status kd_sys_quit_app(const char *location, const char *bundle_id)
{
    (void)bundle_id;
    for (int attempt = 0; attempt < 3; attempt++) {
        pid_list list = processes_in(location);
        if (list.count == 0) {
            free(list.pids);
            return KD_OK;
        }
        EnumWindows(close_window, (LPARAM)&list); /* demande polie : fermer les fenêtres */
        free(list.pids);
        Sleep(2000);
    }
    pid_list list = processes_in(location);
    bool running = list.count > 0;
    free(list.pids);
    return running ? kd_fail(KD_ERR_BUSY, "l'app est toujours ouverte") : KD_OK;
}

kd_status kd_sys_force_quit(const char *location)
{
    pid_list list = processes_in(location);
    for (size_t i = 0; i < list.count; i++) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, list.pids[i]);
        if (h != NULL) {
            TerminateProcess(h, 1);
            CloseHandle(h);
        }
    }
    free(list.pids);
    return KD_OK;
}

/* ---------- Fin de lot (F4.10) et durcissement (F5.5) ---------- */

kd_status kd_sys_end_action(kd_end_action action)
{
    if (action == KD_END_SLEEP) {
        return SetSuspendState(FALSE, FALSE, FALSE) ? KD_OK : kd_fail(KD_ERR_IO, "mise en veille impossible");
    }
    HANDLE token = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        TOKEN_PRIVILEGES tp = {0};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid)) {
            AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL);
        }
        CloseHandle(token);
    }
    UINT flags = action == KD_END_RESTART ? EWX_REBOOT : (EWX_SHUTDOWN | EWX_POWEROFF);
    return ExitWindowsEx(flags, SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_FLAG_PLANNED)
               ? KD_OK
               : kd_fail(KD_ERR_IO, "redémarrage ou arrêt impossible");
}

void kd_sys_harden(void)
{
    /* RedirectionGuard (Windows 11) : le processus refuse de suivre les
     * jonctions créées par un utilisateur non administrateur (F5.5). */
    typedef struct {
        DWORD flags; /* bit 0 : EnforceRedirectionTrust */
    } redirection_policy;
    redirection_policy policy = {1};
    typedef BOOL(WINAPI * set_policy_fn)(int, PVOID, SIZE_T);
    set_policy_fn set_policy =
        (set_policy_fn)(void (*)(void))GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessMitigationPolicy");
    if (set_policy != NULL) {
        set_policy(16 /* ProcessRedirectionTrustPolicy */, &policy, sizeof policy);
    }
}
