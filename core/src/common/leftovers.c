// SPDX-License-Identifier: GPL-3.0-only
// Analyse des restes (F3.1 à F3.3) : classement commun aux deux OS.
//
// La couche système fournit des candidats (entrées des emplacements connus) ;
// ce fichier décide, pour un logiciel donné, ce qui lui appartient et avec
// quelle confiance. Règles de sécurité, appliquées avant tout classement :
// - jamais un emplacement protégé du système (F3.3) ;
// - jamais un dossier qui contient un autre logiciel installé, ni un élément
//   situé dans le dossier d'un autre logiciel ;
// - jamais un reste qui correspond aussi à un autre logiciel installé ;
// - des données personnelles ne sont jamais « Sûres » : elles sont listées.
#include "internal.h"

#include <stdlib.h>
#include <string.h>

/* ---------- Liste de candidats ---------- */

kd_status kd_candidate_add(kd_candidate_list *list, kd_leftover_kind kind, kd_leftover_role role,
                           const char *location, const char *name, const char *parent)
{
    if (location == NULL || name == NULL) {
        return kd_fail(KD_ERR_INVALID, "candidat incomplet");
    }
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 256;
        kd_candidate *items = realloc(list->items, cap * sizeof *items);
        if (items == NULL) {
            return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        }
        list->items = items;
        list->cap = cap;
    }
    kd_candidate *c = &list->items[list->count];
    memset(c, 0, sizeof *c);
    c->kind = kind;
    c->role = role;
    c->location = kd_strdup(location);
    c->name = kd_strdup(name);
    c->parent = kd_strdup(parent);
    if (c->location == NULL || c->name == NULL || (parent != NULL && c->parent == NULL)) {
        free(c->location);
        free(c->name);
        free(c->parent);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    list->count++;
    return KD_OK;
}

void kd_candidate_list_clear(kd_candidate_list *list)
{
    for (size_t i = 0; i < list->count; i++) {
        free(list->items[i].location);
        free(list->items[i].name);
        free(list->items[i].parent);
        free(list->items[i].target);
    }
    free(list->items);
    memset(list, 0, sizeof *list);
}

void kd_leftovers_free(kd_leftovers *leftovers)
{
    if (leftovers == NULL) {
        return;
    }
    for (size_t i = 0; i < leftovers->count; i++) {
        free(leftovers->items[i].location);
    }
    free(leftovers->items);
    free(leftovers);
}

/* ---------- Clés de comparaison ---------- */

/* Minuscules sans accents, lettres et chiffres seulement : « Android Studio »
 * et « AndroidStudio2024.1 » deviennent « androidstudio » et
 * « androidstudio20241 ». */
static void key_of(const char *s, char *out, size_t cap)
{
    char folded[512];
    kd_fold(s, folded, sizeof folded);
    size_t o = 0;
    for (const char *p = folded; *p && o + 1 < cap; p++) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9')) {
            out[o++] = *p;
        }
    }
    out[o] = '\0';
}

static bool starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static bool all_digits(const char *s)
{
    for (; *s; s++) {
        if (*s < '0' || *s > '9') {
            return false;
        }
    }
    return true;
}

/* Vrai si `location` désigne le dossier propre d'un logiciel, et non un
 * dossier général : un installeur mal fait peut déclarer « C:\Program Files »
 * comme dossier d'installation, qui ne doit jamais devenir un reste. */
static bool is_specific_location(const char *location)
{
    static const char *const general[] = {
        "program files", "program files (x86)", "programdata", "users", "windows", "appdata", "local",
        "roaming", "programs", "applications", "library", "application support", "documents", "desktop",
    };
    if (location == NULL) {
        return false;
    }
    int depth = 0;
    const char *last = location;
    for (const char *p = location; *p; p++) {
        if ((*p == '/' || *p == '\\') && p[1] != '\0' && p[1] != '/' && p[1] != '\\') {
            depth++;
            last = p + 1;
        }
    }
    char name[256];
    kd_fold(last, name, sizeof name);
    size_t n = strlen(name);
    while (n > 0 && (name[n - 1] == '/' || name[n - 1] == '\\')) {
        name[--n] = '\0';
    }
    for (size_t i = 0; i < sizeof general / sizeof general[0]; i++) {
        if (strcmp(name, general[i]) == 0) {
            return false;
        }
    }
    /* « C:\Program Files\App » ou « /Applications/App.app » : au moins deux niveaux. */
    return depth >= 2;
}

typedef struct {
    char name[256];       /* nom complet : « androidstudio » */
    char short_name[256]; /* nom sans l'éditeur : « Microsoft Outlook » → « outlook » */
    char publisher[128];  /* premier mot de l'éditeur : « google » */
    char bundle[256];     /* identifiant du bundle (macOS) : « com.google.android.studio » */
    char domain[256];     /* domaine de l'éditeur : « com.google » */
    const char *location; /* dossier d'installation */
} app_keys;

static void make_keys(const kd_app *app, app_keys *k)
{
    memset(k, 0, sizeof *k);
    key_of(app->name, k->name, sizeof k->name);

    if (app->publisher != NULL) {
        char word[128];
        size_t n = strcspn(app->publisher, " ,.");
        if (n >= sizeof word) {
            n = sizeof word - 1;
        }
        memcpy(word, app->publisher, n);
        word[n] = '\0';
        key_of(word, k->publisher, sizeof k->publisher);

        char name_folded[256], pub_folded[128];
        kd_fold(app->name, name_folded, sizeof name_folded);
        kd_fold(word, pub_folded, sizeof pub_folded);
        size_t pn = strlen(pub_folded);
        if (pn > 0 && strncmp(name_folded, pub_folded, pn) == 0 && name_folded[pn] == ' ') {
            key_of(name_folded + pn + 1, k->short_name, sizeof k->short_name);
        }
    }

    if (app->bundle_id != NULL) {
        kd_fold(app->bundle_id, k->bundle, sizeof k->bundle);
        const char *dot = strchr(k->bundle, '.');
        dot = dot ? strchr(dot + 1, '.') : NULL;
        if (dot != NULL) {
            size_t n = (size_t)(dot - k->bundle);
            memcpy(k->domain, k->bundle, n);
            k->domain[n] = '\0';
        }
    }
    k->location = is_specific_location(app->location) ? app->location : NULL;
}

/* Comparaison de chemins sans casse (les systèmes de fichiers des deux OS le
 * sont par défaut) ; `/` et `\` sont équivalents. */
static int path_char(char c)
{
    if (c == '\\') {
        return '/';
    }
    return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

/* Vrai si `path` est `dir` ou se trouve dans `dir`. */
static bool path_inside(const char *path, const char *dir)
{
    if (path == NULL || dir == NULL || dir[0] == '\0') {
        return false;
    }
    size_t i = 0;
    for (; dir[i]; i++) {
        if (path_char(path[i]) != path_char(dir[i])) {
            return false;
        }
    }
    if (i > 0 && path_char(dir[i - 1]) == '/') {
        return true;
    }
    return path[i] == '\0' || path_char(path[i]) == '/';
}

/* ---------- Protection du système (F3.3) ---------- */

static bool is_protected(const kd_candidate *c, const app_keys *self)
{
    static const char *const names[] = {
        "microsoft", "windows", "apple", "packages", "temp", "tmp", "programs", "commonfiles",
        "windowsapps", "installer", "system32", "microsoftnet", "classes", "policies", "wow6432node",
        "clients", "registeredapplications", "intel", "nvidia", "nvidiacorporation", "amd", "realtek",
        "crashreporter", "diagnosticreports", "caches", "preferences", "applicationsupport", "library",
    };
    char key[256];
    key_of(c->name, key, sizeof key);
    if (key[0] == '\0') {
        return true;
    }
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (strcmp(key, names[i]) == 0) {
            return true;
        }
    }
    /* Les éléments d'Apple ne sont proposés que s'ils portent exactement
     * l'identifiant de l'app analysée (Xcode…), y compris sous les formes
     * « group.com.apple.… » et « ÉQUIPE.com.apple.… ». */
    char folded[256];
    kd_fold(c->name, folded, sizeof folded);
    const char *raw = folded;
    if (starts_with(raw, "group.")) {
        raw += 6;
    } else {
        const char *dot = strchr(raw, '.');
        if (dot != NULL && dot - raw == 10) {
            raw = dot + 1;
        }
    }
    if (starts_with(raw, "com.apple.") &&
        !(self->bundle[0] && (strcmp(raw, self->bundle) == 0 ||
                              (starts_with(raw, self->bundle) && raw[strlen(self->bundle)] == '.')))) {
        return true;
    }
    static const char *const system_dirs[] = {
        "C:/Windows", "/System", "/usr", "/bin", "/sbin", "/private/var/db/receipts/com.apple",
    };
    for (size_t i = 0; i < sizeof system_dirs / sizeof system_dirs[0]; i++) {
        if (path_inside(c->location, system_dirs[i])) {
            return true;
        }
    }
    return false;
}

/* ---------- Données personnelles (F4.2) ---------- */

static bool is_personal(const kd_candidate *c)
{
    static const char *const words[] = {
        "saves", "save", "savegames", "savedgames", "mygames", "documents", "profiles", "userdata",
        "avd", "backups", "backup", "worlds",
    };
    if (c->has_documents) {
        return true;
    }
    if (c->role == KD_ROLE_APP || c->kind == KD_LEFTOVER_REGISTRY || c->kind == KD_LEFTOVER_SERVICE ||
        c->kind == KD_LEFTOVER_TASK || c->kind == KD_LEFTOVER_LAUNCHD) {
        return false;
    }
    /* Chaque élément du chemin, à partir du nom du candidat et de son parent. */
    const char *parts[2] = {c->name, c->parent};
    for (int p = 0; p < 2; p++) {
        if (parts[p] == NULL) {
            continue;
        }
        char key[256];
        key_of(parts[p], key, sizeof key);
        for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
            if (strcmp(key, words[i]) == 0) {
                return true;
            }
        }
    }
    return false;
}

/* Vrai si `key` correspond à une suite de mots entiers du nom `name` :
 * « Docker Desktop » contient le mot « docker », mais « ndo-configmap » ne
 * contient pas « figma », qui n'y apparaît qu'au milieu d'un mot. */
static bool matches_words(const char *name, const char *key)
{
    char folded[512];
    kd_fold(name, folded, sizeof folded);
    size_t kn = strlen(key);
    if (kn == 0) {
        return false;
    }
    for (const char *start = folded; *start; start++) {
        bool alnum = (*start >= 'a' && *start <= 'z') || (*start >= '0' && *start <= '9');
        bool boundary = start == folded || !((start[-1] >= 'a' && start[-1] <= 'z') || (start[-1] >= '0' && start[-1] <= '9'));
        if (!alnum || !boundary) {
            continue;
        }
        /* Concatène les mots suivants jusqu'à atteindre la longueur de la clé. */
        size_t k = 0;
        const char *p = start;
        for (; *p && k < kn; p++) {
            bool is_alnum = (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9');
            if (!is_alnum) {
                continue;
            }
            if (*p != key[k]) {
                break;
            }
            k++;
        }
        bool word_end = *p == '\0' || !((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9'));
        if (k == kn && word_end) {
            return true;
        }
    }
    return false;
}

/* ---------- Correspondance ---------- */

enum { MATCH_NONE = -1 };

/* Classe `c` pour l'app décrite par `k`. `strict` ne garde que les
 * correspondances sûres ou probables (pour tester les autres logiciels). */
static int match(const app_keys *k, const kd_candidate *c, bool strict)
{
    if (k->location != NULL &&
        (path_inside(c->location, k->location) || path_inside(c->target, k->location))) {
        return KD_CONFIDENCE_SAFE;
    }

    char raw[256];
    kd_fold(c->name, raw, sizeof raw);

    if (k->bundle[0]) {
        /* Conteneurs de groupe : « group.com.docker » ou « EQHXZ8M8AV.com.google… » */
        const char *id = raw;
        if (starts_with(id, "group.")) {
            id += 6;
        } else {
            const char *dot = strchr(id, '.');
            if (dot != NULL && dot - id == 10) {
                id = dot + 1;
            }
        }
        size_t bn = strlen(k->bundle);
        if (strcmp(id, k->bundle) == 0 || (strncmp(id, k->bundle, bn) == 0 && id[bn] == '.')) {
            return KD_CONFIDENCE_SAFE;
        }
        /* Domaine de l'éditeur (« com.docker.* »), sauf Apple : macOS entier
         * partage « com.apple ». */
        size_t dn = strcmp(k->domain, "com.apple") == 0 ? 0 : strlen(k->domain);
        if (dn > 0 && strncmp(id, k->domain, dn) == 0 && id[dn] == '.') {
            char key[256];
            key_of(id + dn + 1, key, sizeof key);
            if ((k->name[0] && strstr(key, k->name) != NULL) ||
                (strlen(k->short_name) >= 4 && strstr(key, k->short_name) != NULL)) {
                return KD_CONFIDENCE_PROBABLE;
            }
            if (!strict) {
                return KD_CONFIDENCE_UNCERTAIN;
            }
        }
    }

    char key[256];
    key_of(c->name, key, sizeof key);
    if (key[0] == '\0') {
        return MATCH_NONE;
    }
    size_t nn = strlen(k->name);
    if (nn >= 3 && strcmp(key, k->name) == 0) {
        return KD_CONFIDENCE_PROBABLE;
    }
    if (strlen(k->short_name) >= 4 && strcmp(key, k->short_name) == 0) {
        return KD_CONFIDENCE_PROBABLE;
    }
    /* Dossier versionné : « PhpStorm2024.1 » pour « PhpStorm ». */
    if (nn >= 4 && starts_with(key, k->name) && all_digits(key + nn)) {
        return KD_CONFIDENCE_PROBABLE;
    }
    if (strict) {
        return MATCH_NONE;
    }
    /* Le nom de l'app parmi d'autres mots (« Docker Desktop »,
     * « claude-cli-nodejs ») : peut-être un autre outil du même éditeur. */
    if (nn >= 4 && matches_words(c->name, k->name)) {
        return KD_CONFIDENCE_UNCERTAIN;
    }
    if (strlen(k->publisher) >= 4 && strcmp(key, k->publisher) == 0) {
        return KD_CONFIDENCE_UNCERTAIN; /* dossier de l'éditeur */
    }
    return MATCH_NONE;
}

/* ---------- Analyse ---------- */

static int compare_locations(const void *a, const void *b)
{
    const kd_leftover *la = a, *lb = b;
    const char *pa = la->location, *pb = lb->location;
    for (; *pa && *pb; pa++, pb++) {
        int d = path_char(*pa) - path_char(*pb);
        if (d != 0) {
            return d;
        }
    }
    return path_char(*pa) - path_char(*pb);
}

static bool is_path_kind(kd_leftover_kind kind)
{
    return kind == KD_LEFTOVER_FILE || kind == KD_LEFTOVER_DIR || kind == KD_LEFTOVER_SHORTCUT ||
           kind == KD_LEFTOVER_LAUNCHD;
}

static bool quick_role(kd_leftover_role role)
{
    switch (role) {
    case KD_ROLE_APP:
    case KD_ROLE_DATA:
    case KD_ROLE_CACHE:
    case KD_ROLE_PREFERENCES:
    case KD_ROLE_LOGS:
    case KD_ROLE_CONTAINER:
    case KD_ROLE_STATE:
    case KD_ROLE_UNINSTALL:
        return true;
    default:
        return false;
    }
}

void kd_leftovers_filter(kd_leftovers *leftovers, const kd_scan_options *options)
{
    if (leftovers == NULL || options == NULL) {
        return;
    }
    size_t kept = 0;
    for (size_t i = 0; i < leftovers->count; i++) {
        kd_leftover *l = &leftovers->items[i];
        bool drop = options->quick && !quick_role(l->role);
        for (size_t d = 0; !drop && is_path_kind(l->kind) && d < options->excluded_count; d++) {
            const char *dir = options->excluded_dirs[d];
            drop = path_inside(l->location, dir) || path_inside(dir, l->location);
        }
        if (drop) {
            free(l->location);
        } else {
            leftovers->items[kept++] = *l;
        }
    }
    leftovers->count = kept;
}

kd_status kd_leftovers_find(const kd_inventory *inv, size_t index, kd_leftovers **out, const volatile int *cancel)
{
    if (inv == NULL || index >= inv->count || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    kd_candidate_list cands = {0};
    kd_status st = kd_sys_candidates(&inv->apps[index], &cands, cancel);
    if (st == KD_OK) {
        st = kd_leftovers_classify(inv, index, &cands, out, cancel);
    }
    kd_candidate_list_clear(&cands);
    return st;
}

kd_status kd_leftovers_classify(const kd_inventory *inv, size_t index, const kd_candidate_list *candidates,
                                kd_leftovers **out, const volatile int *cancel)
{
    if (inv == NULL || index >= inv->count || candidates == NULL || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    const kd_app *app = &inv->apps[index];

    app_keys self;
    make_keys(app, &self);
    app_keys *others = calloc(inv->count ? inv->count : 1, sizeof *others);
    if (others == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    for (size_t i = 0; i < inv->count; i++) {
        make_keys(&inv->apps[i], &others[i]);
    }

    const kd_candidate_list *cands = candidates;
    kd_status st = KD_OK;

    kd_leftovers *result = calloc(1, sizeof *result);
    size_t cap = 0;
    if (result == NULL && st == KD_OK) {
        st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }

    for (size_t i = 0; st == KD_OK && i < cands->count; i++) {
        if (cancel != NULL && *cancel) {
            st = kd_fail(KD_ERR_CANCELLED, "analyse annulée");
            break;
        }
        const kd_candidate *c = &cands->items[i];
        if (c->kind == KD_LEFTOVER_DIR && !is_specific_location(c->location)) {
            continue; /* jamais un dossier général, même rattaché à l'app */
        }
        int conf = c->owned ? KD_CONFIDENCE_SAFE : MATCH_NONE;
        if (!c->owned) {
            if (is_protected(c, &self)) {
                continue;
            }
            conf = match(&self, c, false);
            if (conf == MATCH_NONE) {
                continue;
            }
        }

        /* Partagé avec un autre logiciel installé : jamais proposé. */
        bool shared = false;
        char key[256];
        key_of(c->name, key, sizeof key);
        bool publisher_folder = self.publisher[0] && strcmp(key, self.publisher) == 0;
        for (size_t j = 0; j < inv->count && !shared; j++) {
            if (j == index) {
                continue;
            }
            const app_keys *o = &others[j];
            if (o->location != NULL &&
                (path_inside(o->location, c->location) || path_inside(c->location, o->location))) {
                shared = true;
            } else if (!c->owned && match(o, c, true) != MATCH_NONE) {
                shared = true;
            } else if (publisher_folder && strcmp(o->publisher, self.publisher) == 0) {
                shared = true;
            }
        }
        if (shared) {
            continue;
        }

        if (c->weak && conf == KD_CONFIDENCE_PROBABLE) {
            conf = KD_CONFIDENCE_UNCERTAIN;
        }

        kd_leftover item = {0};
        item.kind = c->kind;
        item.role = c->role;
        item.confidence = (kd_confidence)conf;
        item.personal = is_personal(c);
        item.needs_admin = c->needs_admin;
        if (item.personal && item.confidence == KD_CONFIDENCE_SAFE) {
            item.confidence = KD_CONFIDENCE_PROBABLE; /* toujours montrées */
        }
        item.size = -1;
        item.files = 1;
        if (is_path_kind(c->kind)) {
            int64_t size = 0, files = 0;
            kd_status ms = kd_sys_size(c->location, &size, &files, cancel);
            if (ms == KD_ERR_CANCELLED) {
                st = ms;
                break;
            }
            if (ms == KD_OK) {
                item.size = size;
                item.files = files > 0 ? files : 1;
            }
        }
        /* Conteneur volumineux (images, volumes…) : montré plutôt que supprimé
         * en silence. Au-delà de 5 Go Probable, de 30 Go Incertain
         * (décision du 01/12/2026). */
        if (c->role == KD_ROLE_CONTAINER && item.size > 0) {
            const int64_t go = 1000LL * 1000 * 1000;
            if (item.size > 30 * go) {
                item.confidence = KD_CONFIDENCE_UNCERTAIN;
            } else if (item.size > 5 * go && item.confidence == KD_CONFIDENCE_SAFE) {
                item.confidence = KD_CONFIDENCE_PROBABLE;
            }
        }
        item.location = kd_strdup(c->location);
        if (item.location == NULL) {
            st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
            break;
        }
        if (result->count == cap) {
            cap = cap ? cap * 2 : 32;
            kd_leftover *items = realloc(result->items, cap * sizeof *items);
            if (items == NULL) {
                free(item.location);
                st = kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
                break;
            }
            result->items = items;
        }
        result->items[result->count++] = item;
    }

    free(others);
    if (st != KD_OK) {
        kd_leftovers_free(result);
        return st;
    }

    /* Un élément situé dans un dossier déjà retenu fait double emploi. Si le
     * dossier est moins sûr que l'élément (dossier d'éditeur incertain qui
     * contient le dossier précis de l'app), c'est le dossier qui s'efface. */
    qsort(result->items, result->count, sizeof *result->items, compare_locations);
    for (size_t i = 0; i < result->count; i++) {
        kd_leftover *dir = &result->items[i];
        if (dir->kind != KD_LEFTOVER_DIR || dir->location == NULL) {
            continue;
        }
        for (size_t j = 0; j < result->count; j++) {
            const kd_leftover *it = &result->items[j];
            if (j != i && it->location != NULL && it->confidence < dir->confidence &&
                path_inside(it->location, dir->location)) {
                free(dir->location);
                dir->location = NULL; /* retiré ci-dessous */
                break;
            }
        }
    }
    size_t removed = 0;
    for (size_t i = 0; i < result->count; i++) {
        if (result->items[i].location == NULL) {
            removed++;
        } else {
            result->items[i - removed] = result->items[i];
        }
    }
    result->count -= removed;
    size_t kept = 0;
    for (size_t i = 0; i < result->count; i++) {
        kd_leftover *it = &result->items[i];
        bool nested = false;
        for (size_t j = 0; j < kept && !nested && is_path_kind(it->kind); j++) {
            const kd_leftover *dir = &result->items[j];
            nested = dir->kind == KD_LEFTOVER_DIR && path_inside(it->location, dir->location);
        }
        if (nested) {
            free(it->location);
            continue;
        }
        result->items[kept++] = *it;
    }
    result->count = kept;
    *out = result;
    return KD_OK;
}
