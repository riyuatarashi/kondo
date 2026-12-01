// SPDX-License-Identifier: GPL-3.0-only
// Tests du cœur de Kondo (µnit).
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

    int64_t total = -1;
    munit_assert_int(kd_size_measure(root, &total, NULL), ==, KD_OK);
    munit_assert_int64(total, ==, 60);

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

    int64_t total = -1;
    munit_assert_int(kd_size_measure(root, &total, NULL), ==, KD_OK);
    munit_assert_int64(total, ==, 5);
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

static MunitTest tests[] = {
    {"/search/fold", test_fold, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/search/matches", test_matches, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/search/compare", test_compare, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/size/measure", test_size, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/size/never-follows-links", test_size_never_follows_links, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/size/fingerprint", test_fingerprint, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/db/roundtrip", test_db, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/inventory/load", test_inventory, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
};

static const MunitSuite suite = {"/kondo", tests, NULL, 1, MUNIT_SUITE_OPTION_NONE};

int main(int argc, char *argv[])
{
    return munit_suite_main(&suite, NULL, argc, argv);
}
