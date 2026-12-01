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
static kd_status walk(const wchar_t *dir, int64_t *total, const volatile int *cancel)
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
            status = walk(child, total, cancel);
            free(child);
        } else {
            *total += ((int64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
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

kd_status kd_sys_size(const char *path, int64_t *out, const volatile int *cancel)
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
        status = KD_OK;
    } else {
        int64_t total = 0;
        status = walk(w, &total, cancel);
        if (status == KD_OK) {
            *out = total;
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
