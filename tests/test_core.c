// SPDX-License-Identifier: GPL-3.0-only
// Tests du cœur de Kondo (µnit).
#include "internal.h"
#include "kondo/kondo.h"
#include "munit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define make_dir(p) _mkdir(p)
#define get_pid() _getpid()
#define SEP "\\"
#else
#include <sys/stat.h>
#include <unistd.h>
#define make_dir(p) mkdir((p), 0700)
#define get_pid() getpid()
#define SEP "/"
#endif

/* ---------- Outils ---------- */

static void write_file(const char *path, size_t bytes)
{
    FILE *f = fopen(path, "wb");
    munit_assert_not_null(f);
    for (size_t i = 0; i < bytes; i++) {
        fputc('k', f);
    }
    fclose(f);
}

/* Dossier de test dans le dossier temporaire du système, jamais dans le
 * dossier courant (qui peut être la racine du projet, depuis un IDE). */
static void temp_dir(char *out, size_t cap, const char *name)
{
    const char *base = getenv("TMPDIR");
    if (base == NULL || base[0] == '\0') {
        base = getenv("TEMP");
    }
    if (base == NULL || base[0] == '\0') {
        base = ".";
    }
    size_t n = strlen(base);
    const char *sep = (n > 0 && (base[n - 1] == '/' || base[n - 1] == '\\')) ? "" : SEP;
    snprintf(out, cap, "%s%skondo-test-%d-%s", base, sep, (int)get_pid(), name);
    munit_assert_int(make_dir(out), ==, 0);
}

static kd_app make_app(const char *name, const char *publisher)
{
    kd_app app = {0};
    app.id = (char *)name;
    app.name = (char *)name;
    app.publisher = (char *)publisher;
    app.declared_size = -1;
    return app;
}

/* ---------- Recherche (F2.1) ---------- */

static MunitResult test_fold(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    char out[64];
    kd_fold("Éditeur ÉTÉ", out, sizeof out);
    munit_assert_string_equal(out, "editeur ete");
    kd_fold("ŒUVRE Ça", out, sizeof out);
    munit_assert_string_equal(out, "oeuvre ca");
    kd_fold("日本 Ab", out, sizeof out);
    munit_assert_string_equal(out, "日本 ab");
    kd_fold(NULL, out, sizeof out);
    munit_assert_string_equal(out, "");
    return MUNIT_OK;
}

static MunitResult test_matches(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_app app = make_app("Android Studio", "Google LLC");
    munit_assert_true(kd_app_matches(&app, ""));
    munit_assert_true(kd_app_matches(&app, "studio"));
    munit_assert_true(kd_app_matches(&app, "ANDRO"));
    munit_assert_true(kd_app_matches(&app, "google"));
    munit_assert_false(kd_app_matches(&app, "steam"));

    kd_app accent = make_app("Éditeur de cartes", NULL);
    munit_assert_true(kd_app_matches(&accent, "editeur"));
    munit_assert_true(kd_app_matches(&accent, "ÉDITEUR"));
    munit_assert_false(kd_app_matches(&accent, "google"));
    return MUNIT_OK;
}

/* ---------- Tri (F2.2) ---------- */

static MunitResult test_compare(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_app dune = make_app("Dune", "B");
    kd_app eclair = make_app("Éclair", NULL);
    kd_app fable = make_app("fable", "A");

    munit_assert_int(kd_app_compare(&dune, &eclair, KD_SORT_NAME, 0, 0), <, 0);
    munit_assert_int(kd_app_compare(&eclair, &fable, KD_SORT_NAME, 0, 0), <, 0);
    munit_assert_int(kd_app_compare(&dune, &fable, KD_SORT_SIZE, 10, 5), >, 0);
    /* Éditeur inconnu toujours en dernier. */
    munit_assert_int(kd_app_compare(&eclair, &fable, KD_SORT_PUBLISHER, 0, 0), >, 0);
    munit_assert_int(kd_app_compare(&fable, &dune, KD_SORT_PUBLISHER, 0, 0), <, 0);

    dune.install_date = 100;
    fable.install_date = 200;
    munit_assert_int(kd_app_compare(&dune, &fable, KD_SORT_INSTALL_DATE, 0, 0), <, 0);
    return MUNIT_OK;
}

/* ---------- Tailles (F1.5, F5.5) ---------- */

static MunitResult test_size(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    char root[256], path[512];
    temp_dir(root, sizeof root, "size");
    snprintf(path, sizeof path, "%s" SEP "a.bin", root);
    write_file(path, 10);
    snprintf(path, sizeof path, "%s" SEP "b.bin", root);
    write_file(path, 20);
    snprintf(path, sizeof path, "%s" SEP "sub", root);
    munit_assert_int(make_dir(path), ==, 0);
    snprintf(path, sizeof path, "%s" SEP "sub" SEP "c.bin", root);
    write_file(path, 30);

    /* La taille est l'espace occupé sur le disque (blocs entiers sur macOS) :
     * au moins les 60 octets écrits, et exactement 3 fichiers. */
    int64_t total = -1, files = -1;
    munit_assert_int(kd_size_measure(root, &total, NULL), ==, KD_OK);
    munit_assert_int64(total, >=, 60);
    munit_assert_int(kd_sys_size(root, &total, &files, NULL), ==, KD_OK);
    munit_assert_int64(files, ==, 3);

    volatile int cancel = 1;
    munit_assert_int(kd_size_measure(root, &total, &cancel), ==, KD_ERR_CANCELLED);
    return MUNIT_OK;
}

static MunitResult test_size_never_follows_links(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
#ifdef _WIN32
    /* Créer une jonction demande des API de bas niveau : couvert en tranche F5.5. */
    return MUNIT_SKIP;
#else
    char root[256], outside[256], path[512], abs_outside[1024];
    temp_dir(root, sizeof root, "links");
    temp_dir(outside, sizeof outside, "outside");
    snprintf(path, sizeof path, "%s/big.bin", outside);
    write_file(path, 1000);
    snprintf(path, sizeof path, "%s/small.bin", root);
    write_file(path, 5);

    munit_assert_not_null(realpath(outside, abs_outside));
    snprintf(path, sizeof path, "%s/piege", root);
    munit_assert_int(symlink(abs_outside, path), ==, 0);

    /* Seul small.bin est compté : le lien vers big.bin n'est pas suivi. */
    int64_t total = -1, files = -1;
    munit_assert_int(kd_sys_size(root, &total, &files, NULL), ==, KD_OK);
    munit_assert_int64(files, ==, 1);
    return MUNIT_OK;
#endif
}

static MunitResult test_fingerprint(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_app app = make_app("Jeu A", "Éditeur A");
    app.version = (char *)"1.0";
    char a[17], b[17], c[17];
    munit_assert_int(kd_app_fingerprint(&app, a), ==, KD_OK);
    munit_assert_int(kd_app_fingerprint(&app, b), ==, KD_OK);
    munit_assert_string_equal(a, b);
    munit_assert_size(strlen(a), ==, 16);
    app.version = (char *)"1.1";
    munit_assert_int(kd_app_fingerprint(&app, c), ==, KD_OK);
    munit_assert_string_not_equal(a, c);
    return MUNIT_OK;
}

/* ---------- Base locale (ADR-011) ---------- */

static MunitResult test_db(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    char root[256], path[512];
    temp_dir(root, sizeof root, "db");
    snprintf(path, sizeof path, "%s" SEP "kondo.db", root);

    kd_db *db = NULL;
    munit_assert_int(kd_db_open(path, &db), ==, KD_OK);

    int64_t size = 0;
    munit_assert_int(kd_db_size_get(db, "app", "fp1", &size), ==, KD_ERR_NOT_FOUND);
    munit_assert_int(kd_db_size_put(db, "app", "fp1", 42), ==, KD_OK);
    munit_assert_int(kd_db_size_get(db, "app", "fp1", &size), ==, KD_OK);
    munit_assert_int64(size, ==, 42);
    /* Empreinte différente : le logiciel a changé, il faut le remesurer. */
    munit_assert_int(kd_db_size_get(db, "app", "fp2", &size), ==, KD_ERR_NOT_FOUND);

    char *value = NULL;
    munit_assert_int(kd_db_setting_get(db, "fenetre.largeur", &value), ==, KD_ERR_NOT_FOUND);
    munit_assert_int(kd_db_setting_set(db, "fenetre.largeur", "1280"), ==, KD_OK);
    munit_assert_int(kd_db_setting_set(db, "fenetre.largeur", "1440"), ==, KD_OK);
    munit_assert_int(kd_db_setting_get(db, "fenetre.largeur", &value), ==, KD_OK);
    munit_assert_string_equal(value, "1440");
    free(value);
    kd_db_close(db);

    /* Réouverture : les données et le schéma sont conservés. */
    munit_assert_int(kd_db_open(path, &db), ==, KD_OK);
    munit_assert_int(kd_db_size_get(db, "app", "fp1", &size), ==, KD_OK);
    kd_db_close(db);
    return MUNIT_OK;
}

/* ---------- Inventaire (F1.1) ---------- */

static MunitResult test_inventory(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_inventory *inv = NULL;
    munit_assert_int(kd_inventory_load(&inv), ==, KD_OK);
    munit_assert_not_null(inv);
    for (size_t i = 0; i < inv->count; i++) {
        munit_assert_not_null(inv->apps[i].id);
        munit_assert_not_null(inv->apps[i].name);
        for (size_t j = i + 1; j < inv->count; j++) {
            munit_assert_string_not_equal(inv->apps[i].id, inv->apps[j].id);
        }
    }
    kd_inventory_free(inv);
    return MUNIT_OK;
}

/* ---------- Restes (F3) ---------- */

static kd_app fake_app(const char *name, const char *publisher, const char *location, const char *bundle)
{
    kd_app app = {0};
    app.id = (char *)name;
    app.name = (char *)name;
    app.publisher = (char *)publisher;
    app.location = (char *)location;
    app.bundle_id = (char *)bundle;
    app.declared_size = -1;
    return app;
}

static void add(kd_candidate_list *list, kd_leftover_kind kind, kd_leftover_role role, const char *location,
                const char *name, const char *parent)
{
    munit_assert_int(kd_candidate_add(list, kind, role, location, name, parent), ==, KD_OK);
}

/* Le reste à cet emplacement, ou NULL s'il n'est pas proposé. */
static const kd_leftover *found(const kd_leftovers *l, const char *location)
{
    for (size_t i = 0; i < l->count; i++) {
        if (strcmp(l->items[i].location, location) == 0) {
            return &l->items[i];
        }
    }
    return NULL;
}

static MunitResult test_leftovers_classify(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_app apps[] = {
        fake_app("Android Studio", "Google LLC", "/Applications/Android Studio.app", "com.google.android.studio"),
        fake_app("Google Chrome", "Google LLC", "/Applications/Google Chrome.app", "com.google.Chrome"),
    };
    kd_inventory inv = {apps, 2};
    kd_candidate_list c = {0};
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_APP, "/Applications/Android Studio.app", "Android Studio", NULL);
    c.items[c.count - 1].owned = true;
    add(&c, KD_LEFTOVER_FILE, KD_ROLE_PREFERENCES, "/u/Library/Preferences/com.google.android.studio.plist",
        "com.google.android.studio", NULL);
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_CACHE, "/u/Library/Caches/Google/AndroidStudio2024.1", "AndroidStudio2024.1",
        "Google");
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/Library/Application Support/Google", "Google", NULL);
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_CACHE, "/u/Library/Caches/com.google.Chrome", "com.google.Chrome", NULL);
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/Library/Application Support/AndroidStudio Helper",
        "AndroidStudio Helper", NULL);
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/.android", ".android", NULL);

    kd_leftovers *l = NULL;
    munit_assert_int(kd_leftovers_classify(&inv, 0, &c, &l, NULL), ==, KD_OK);
    const kd_leftover *x;
    munit_assert_not_null(x = found(l, "/Applications/Android Studio.app"));
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_SAFE);
    munit_assert_not_null(x = found(l, "/u/Library/Preferences/com.google.android.studio.plist"));
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_SAFE);
    munit_assert_not_null(x = found(l, "/u/Library/Caches/Google/AndroidStudio2024.1"));
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_PROBABLE);
    munit_assert_not_null(x = found(l, "/u/Library/Application Support/AndroidStudio Helper"));
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_UNCERTAIN);
    /* Dossier de l'éditeur partagé avec Chrome, données de Chrome : jamais. */
    munit_assert_null(found(l, "/u/Library/Application Support/Google"));
    munit_assert_null(found(l, "/u/Library/Caches/com.google.Chrome"));
    /* « .android » ne porte pas le nom d'Android Studio. */
    munit_assert_null(found(l, "/u/.android"));
    kd_leftovers_free(l);
    kd_candidate_list_clear(&c);
    return MUNIT_OK;
}

static MunitResult test_leftovers_words(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_app apps[] = {fake_app("Figma", "Figma, Inc.", "/Applications/Figma.app", "com.figma.Desktop")};
    kd_inventory inv = {apps, 1};
    kd_candidate_list c = {0};
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/Library/Application Support/Figma", "Figma", NULL);
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/Library/Application Support/Figma Agent", "Figma Agent", NULL);
    add(&c, KD_LEFTOVER_FILE, KD_ROLE_DATA, "/u/Library/Application Support/x/ndo-configmap.json",
        "ndo-configmap.json", "x");
    kd_leftovers *l = NULL;
    munit_assert_int(kd_leftovers_classify(&inv, 0, &c, &l, NULL), ==, KD_OK);
    const kd_leftover *x;
    munit_assert_not_null(x = found(l, "/u/Library/Application Support/Figma"));
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_PROBABLE);
    munit_assert_not_null(x = found(l, "/u/Library/Application Support/Figma Agent"));
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_UNCERTAIN);
    /* « figma » n'apparaît qu'au milieu d'un mot (con-figma-p). */
    munit_assert_null(found(l, "/u/Library/Application Support/x/ndo-configmap.json"));
    kd_leftovers_free(l);
    kd_candidate_list_clear(&c);
    return MUNIT_OK;
}

static MunitResult test_leftovers_safety(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    /* Un installeur mal fait déclare « C:\Program Files » comme dossier. */
    kd_app apps[] = {
        fake_app("Claude", "Anthropic PBC", "C:\\Program Files", NULL),
        fake_app("Outil", "Éditeur", "C:\\Program Files\\Outil", NULL),
    };
    kd_inventory inv = {apps, 2};
    kd_candidate_list c = {0};
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_APP, "C:\\Program Files", "Program Files", NULL);
    c.items[c.count - 1].owned = true;
    add(&c, KD_LEFTOVER_FILE, KD_ROLE_DATA, "C:\\Windows\\System32\\claude.dll", "claude", "System32");
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_CACHE, "/u/Library/Caches", "Caches", NULL);
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/.claude", ".claude", NULL);
    c.items[c.count - 1].weak = true;
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "C:\\Program Files\\Outil\\Claude", "Claude", "Outil");
    kd_leftovers *l = NULL;
    munit_assert_int(kd_leftovers_classify(&inv, 0, &c, &l, NULL), ==, KD_OK);
    /* Jamais un dossier général, ni le système, ni un dossier racine. */
    munit_assert_null(found(l, "C:\\Program Files"));
    munit_assert_null(found(l, "C:\\Windows\\System32\\claude.dll"));
    munit_assert_null(found(l, "/u/Library/Caches"));
    /* Jamais dans le dossier d'un autre logiciel installé. */
    munit_assert_null(found(l, "C:\\Program Files\\Outil\\Claude"));
    /* Dossier caché du profil : au mieux incertain (souvent un outil en ligne de commande). */
    const kd_leftover *x;
    munit_assert_not_null(x = found(l, "/u/.claude"));
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_UNCERTAIN);
    kd_leftovers_free(l);
    kd_candidate_list_clear(&c);
    return MUNIT_OK;
}

static MunitResult test_leftovers_personal_nested(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_app apps[] = {
        fake_app("Jeu A", "Éditeur A", "D:\\Jeux\\Jeu A", NULL),
        fake_app("Android Studio", "Google LLC", "/Applications/Android Studio.app", "com.google.android.studio"),
    };
    kd_inventory inv = {apps, 2};
    kd_candidate_list c = {0};
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "C:\\Users\\t\\Documents\\My Games\\Jeu A", "Jeu A", "My Games");
    kd_leftovers *l = NULL;
    munit_assert_int(kd_leftovers_classify(&inv, 0, &c, &l, NULL), ==, KD_OK);
    const kd_leftover *x;
    munit_assert_not_null(x = found(l, "C:\\Users\\t\\Documents\\My Games\\Jeu A"));
    munit_assert_true(x->personal);
    munit_assert_int(x->confidence, ==, KD_CONFIDENCE_PROBABLE);
    kd_leftovers_free(l);
    kd_candidate_list_clear(&c);

    /* Dossier d'éditeur (seul logiciel Google installé) contenant le dossier
     * précis de l'app : le dossier précis est gardé, l'éditeur écarté. */
    kd_inventory solo = {&apps[1], 1};
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/Library/Application Support/Google", "Google", NULL);
    add(&c, KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/Library/Application Support/Google/AndroidStudio2024.1",
        "AndroidStudio2024.1", "Google");
    munit_assert_int(kd_leftovers_classify(&solo, 0, &c, &l, NULL), ==, KD_OK);
    munit_assert_null(found(l, "/u/Library/Application Support/Google"));
    munit_assert_not_null(found(l, "/u/Library/Application Support/Google/AndroidStudio2024.1"));
    kd_leftovers_free(l);
    kd_candidate_list_clear(&c);
    return MUNIT_OK;
}

/* Analyse réelle sur les premiers logiciels de la machine : sous Windows, la
 * CI exerce ainsi le registre, les services et les tâches planifiées. */
static MunitResult test_leftovers_real(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_inventory *inv = NULL;
    munit_assert_int(kd_inventory_load(&inv), ==, KD_OK);
    for (size_t i = 0; i < inv->count && i < 3; i++) {
        kd_leftovers *l = NULL;
        kd_status st = kd_leftovers_find(inv, i, &l, NULL);
        if (st != KD_OK) {
            munit_errorf("analyse de %s : %s", inv->apps[i].name, kd_last_error());
        }
        for (size_t j = 0; j < l->count; j++) {
            munit_assert_not_null(l->items[j].location);
        }
        kd_leftovers_free(l);
    }
    kd_inventory_free(inv);
    return MUNIT_OK;
}

static MunitTest tests[] = {
    {"/search/fold", test_fold, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/search/matches", test_matches, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/search/compare", test_compare, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/size/measure", test_size, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/size/never-follows-links", test_size_never_follows_links, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/size/fingerprint", test_fingerprint, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/db/roundtrip", test_db, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/inventory/load", test_inventory, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/leftovers/classify", test_leftovers_classify, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/leftovers/words", test_leftovers_words, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/leftovers/safety", test_leftovers_safety, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/leftovers/personal-nested", test_leftovers_personal_nested, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/leftovers/real", test_leftovers_real, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
};

static const MunitSuite suite = {"/kondo", tests, NULL, 1, MUNIT_SUITE_OPTION_NONE};

int main(int argc, char *argv[])
{
    return munit_suite_main(&suite, NULL, argc, argv);
}
