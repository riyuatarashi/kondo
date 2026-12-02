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
#include <stdlib.h>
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

/* ---------- Plan (F4, F6, ADR-030) ---------- */

static MunitResult test_plan_build(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_app apps[] = {fake_app("Outil", "Éditeur", "/tmp/kondo-inexistant/Outil.app", "com.editeur.outil")};
    kd_inventory inv = {apps, 1};
    kd_leftover items[] = {
        {KD_LEFTOVER_DIR, KD_ROLE_DATA, KD_CONFIDENCE_PROBABLE, (char *)"/u/data", 10, 2, false, false},
        {KD_LEFTOVER_LAUNCHD, KD_ROLE_STARTUP, KD_CONFIDENCE_PROBABLE, (char *)"/u/agent.plist", 1, 1, false, false},
        {KD_LEFTOVER_DIR, KD_ROLE_DATA, KD_CONFIDENCE_UNCERTAIN, (char *)"/u/peut-etre", 5, 1, false, false},
        {KD_LEFTOVER_DIR, KD_ROLE_APP, KD_CONFIDENCE_SAFE, (char *)"/tmp/kondo-inexistant/Outil.app", 100, 9, false, false},
        {KD_LEFTOVER_DIR, KD_ROLE_DATA, KD_CONFIDENCE_PROBABLE, (char *)"/u/Saves", 7, 1, true, false},
    };
    kd_leftovers left = {items, 5};
    /* Données décochées : l'incertain (2) et les données personnelles (4). */
    bool checked[] = {true, true, false, false, false};
    kd_plan_input in = {0, &left, checked};
    kd_plan *plan = NULL;
    munit_assert_int(kd_plan_build(&inv, &in, 1, &plan), ==, KD_OK);

    /* Fermeture de l'app, arrêt du LaunchAgent, puis suppressions. */
    munit_assert_size(plan->count, ==, 4);
    munit_assert_int(plan->ops[0].kind, ==, KD_OP_QUIT_APP);
    munit_assert_int(plan->ops[1].kind, ==, KD_OP_DELETE_LAUNCHD);
    for (size_t i = 0; i < plan->count; i++) {
        munit_assert_string_not_equal(plan->ops[i].target, "/u/peut-etre");
        munit_assert_string_not_equal(plan->ops[i].target, "/u/Saves");
    }
    bool has_app = false, has_data = false;
    for (size_t i = 2; i < plan->count; i++) {
        munit_assert_int(plan->ops[i].kind, ==, KD_OP_DELETE_PATH);
        has_app |= strcmp(plan->ops[i].target, "/tmp/kondo-inexistant/Outil.app") == 0; /* sûr : toujours */
        has_data |= strcmp(plan->ops[i].target, "/u/data") == 0;
    }
    munit_assert_true(has_app && has_data);
    kd_plan_free(plan);
    return MUNIT_OK;
}

static MunitResult test_plan_roundtrip(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    kd_op ops[] = {
        {KD_OP_RUN_UNINSTALLER, 3, (char *)"HKLM64\\{ABC}", (char *)"\"C:\\X\\unins000.exe\" /S",
         (char *)"Éditeur\tSAS", -1, 0, true, KD_TRUST_SIGNED, 30},
        {KD_OP_DELETE_PATH, 3, (char *)"mac:com.x:/Applications/X.app", (char *)"/u/a\\b\nc", NULL, 42, 7, false,
         KD_TRUST_NONE, 0},
    };
    kd_plan plan = {ops, 2};
    char *text = kd_plan_serialize(&plan);
    munit_assert_not_null(text);
    kd_plan *back = NULL;
    munit_assert_int(kd_plan_parse(text, &back), ==, KD_OK);
    munit_assert_size(back->count, ==, 2);
    munit_assert_int(back->ops[0].kind, ==, KD_OP_RUN_UNINSTALLER);
    munit_assert_size(back->ops[0].app, ==, 3);
    munit_assert_true(back->ops[0].needs_admin);
    munit_assert_int(back->ops[0].trust, ==, KD_TRUST_SIGNED);
    munit_assert_int(back->ops[0].timeout_min, ==, 30);
    munit_assert_string_equal(back->ops[0].target, "\"C:\\X\\unins000.exe\" /S");
    munit_assert_string_equal(back->ops[0].detail, "Éditeur\tSAS");
    munit_assert_string_equal(back->ops[1].target, "/u/a\\b\nc");
    munit_assert_null(back->ops[1].detail);
    munit_assert_string_equal(back->ops[0].app_id, "HKLM64\\{ABC}");
    munit_assert_string_equal(back->ops[1].app_id, "mac:com.x:/Applications/X.app");
    munit_assert_int64(back->ops[1].size, ==, 42);
    munit_assert_int64(back->ops[1].files, ==, 7);
    kd_plan_free(back);
    free(text);

    /* Un plan mal formé est refusé (le processus administrateur s'y fie). */
    munit_assert_int(kd_plan_parse("99\t0\t1\t0\t0\t0\t0\t/x\t\tid\n", &back), ==, KD_ERR_INVALID);
    munit_assert_int(kd_plan_parse("2\t0\t1\t0\t0\t0\t0\t/x\t\t\n", &back), ==, KD_ERR_INVALID); /* sans logiciel */
    munit_assert_int(kd_plan_parse("2\t0\t1\n", &back), ==, KD_ERR_INVALID);
    munit_assert_int(kd_plan_parse("1\t0\t1\t1\t0\t0\t-5\t/x\t\tid\n", &back), ==, KD_ERR_INVALID); /* délai */
    return MUNIT_OK;
}

/* ---------- Suppression sans suivre les liens (F5.5) ---------- */

/* Lien vers `target` à l'emplacement `link` : lien symbolique sur macOS,
 * jonction sous Windows (sans droits administrateur). */
static bool make_link(const char *target, const char *link)
{
#ifdef _WIN32
    char cmd[2048];
    snprintf(cmd, sizeof cmd, "cmd /c mklink /J \"%s\" \"%s\" >NUL 2>&1", link, target);
    return system(cmd) == 0;
#else
    return symlink(target, link) == 0;
#endif
}

static void absolute(const char *rel, char *out, size_t cap)
{
#ifdef _WIN32
    munit_assert_not_null(_fullpath(out, rel, cap));
#else
    char buf[4096];
    munit_assert_not_null(realpath(rel, buf));
    snprintf(out, cap, "%s", buf);
#endif
}

static MunitResult test_delete_never_follows(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    char rel_root[256], rel_out[256], root[1024], outside[1024], path[1200];
    temp_dir(rel_root, sizeof rel_root, "del");
    temp_dir(rel_out, sizeof rel_out, "del-outside");
    absolute(rel_root, root, sizeof root);
    absolute(rel_out, outside, sizeof outside);
    snprintf(path, sizeof path, "%s" SEP "precieux.txt", outside);
    write_file(path, 100);

    /* Dossier à supprimer : un fichier, un sous-dossier et un lien piégé vers l'extérieur. */
    char victim[1200], link[1300];
    snprintf(victim, sizeof victim, "%s" SEP "app", root);
    munit_assert_int(make_dir(victim), ==, 0);
    snprintf(path, sizeof path, "%s" SEP "a.bin", victim);
    write_file(path, 10);
    snprintf(path, sizeof path, "%s" SEP "sous", victim);
    munit_assert_int(make_dir(path), ==, 0);
    snprintf(link, sizeof link, "%s" SEP "piege", victim);
    if (!make_link(outside, link)) {
        return MUNIT_SKIP;
    }

    kd_op op = {KD_OP_DELETE_PATH, 0, (char *)"test", victim, NULL, -1, 1, false, KD_TRUST_NONE, 0};
    munit_assert_int(kd_op_execute(&op, NULL, NULL, NULL, NULL), ==, KD_OK);
    munit_assert_false(kd_sys_path_exists(victim));
    /* La cible du lien est intacte. */
    snprintf(path, sizeof path, "%s" SEP "precieux.txt", outside);
    munit_assert_true(kd_sys_path_exists(path));
    return MUNIT_OK;
}

static MunitResult test_delete_refuses_redirected_parent(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    char rel_root[256], root[1024], real_dir[1200], link[1200], path[1300];
    temp_dir(rel_root, sizeof rel_root, "redir");
    absolute(rel_root, root, sizeof root);
    snprintf(real_dir, sizeof real_dir, "%s" SEP "vrai", root);
    munit_assert_int(make_dir(real_dir), ==, 0);
    snprintf(path, sizeof path, "%s" SEP "victime.txt", real_dir);
    write_file(path, 10);
    /* Un parent remplacé par un lien depuis l'analyse : la suppression est refusée. */
    snprintf(link, sizeof link, "%s" SEP "lien", root);
    if (!make_link(real_dir, link)) {
        return MUNIT_SKIP;
    }
    snprintf(path, sizeof path, "%s" SEP "victime.txt", link);
    kd_op op = {KD_OP_DELETE_PATH, 0, (char *)"test", path, NULL, -1, 1, false, KD_TRUST_NONE, 0};
    munit_assert_int(kd_op_execute(&op, NULL, NULL, NULL, NULL), ==, KD_ERR_REFUSED);
    snprintf(path, sizeof path, "%s" SEP "victime.txt", real_dir);
    munit_assert_true(kd_sys_path_exists(path));

    /* Chemin relatif : refusé. */
    kd_op rel = {KD_OP_DELETE_PATH, 0, (char *)"test", (char *)"relatif" SEP "x", NULL, -1, 1, false, KD_TRUST_NONE, 0};
    munit_assert_true(kd_sys_path_exists("relatif") == false);
    munit_assert_int(kd_sys_delete_path(rel.target, &rel, NULL, NULL, NULL), ==, KD_ERR_REFUSED);
    return MUNIT_OK;
}

static MunitResult test_db_journal(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    char root[256], path[512];
    temp_dir(root, sizeof root, "journal");
    snprintf(path, sizeof path, "%s" SEP "kondo.db", root);
    kd_db *db = NULL;
    munit_assert_int(kd_db_open(path, &db), ==, KD_OK);
    int64_t batch = 0, step = 0;
    munit_assert_int(kd_db_batch_begin(db, &batch), ==, KD_OK);
    munit_assert_int64(batch, >, 0);
    kd_op op = {KD_OP_DELETE_PATH, 0, (char *)"id", (char *)"/u/x", NULL, 5, 1, false, KD_TRUST_NONE, 0};
    munit_assert_int(kd_db_step_begin(db, batch, 1, &op, &step), ==, KD_OK);
    munit_assert_int(kd_db_step_end(db, step, "done", NULL), ==, KD_OK);
    munit_assert_int(kd_db_log(db, batch, "Outil", "deleted", "/u/x", 5, "ok"), ==, KD_OK);
    munit_assert_int(kd_db_batch_end(db, batch, "done", 5), ==, KD_OK);
    kd_db_close(db);
    return MUNIT_OK;
}

/* Réglages de l'utilisateur : mode Rapide et dossiers exclus (F3.4, F3.5). */
static MunitResult test_leftovers_filter(const MunitParameter params[], void *data)
{
    (void)params;
    (void)data;
    static const struct {
        kd_leftover_kind kind;
        kd_leftover_role role;
        const char *location;
    } src[] = {
        {KD_LEFTOVER_DIR, KD_ROLE_DATA, "/u/Library/Application Support/Outil"},
        {KD_LEFTOVER_DIR, KD_ROLE_CACHE, "/u/Projets/Outil/cache"},       /* dans un dossier exclu */
        {KD_LEFTOVER_DIR, KD_ROLE_OTHER, "/u/Musique"},                   /* contient un dossier exclu */
        {KD_LEFTOVER_LAUNCHD, KD_ROLE_STARTUP, "/u/Library/LaunchAgents/x.plist"},
        {KD_LEFTOVER_REGISTRY, KD_ROLE_REGISTRY, "HKCU\\Software\\Outil"},
        {KD_LEFTOVER_DIR, KD_ROLE_PREFERENCES, "C:\\Users\\u\\PROJETS2\\x"}, /* nom voisin : gardé */
    };
    const size_t n = sizeof src / sizeof src[0];
    kd_leftovers l = {calloc(n, sizeof(kd_leftover)), n};
    for (size_t i = 0; i < n; i++) {
        l.items[i].kind = src[i].kind;
        l.items[i].role = src[i].role;
        l.items[i].location = strdup(src[i].location);
    }
    const char *dirs[] = {"/u/Projets", "/u/Musique/Albums", "C:\\Users\\u\\Projets"};
    kd_scan_options deep = {false, dirs, 3};
    kd_leftovers_filter(&l, &deep);
    munit_assert_size(l.count, ==, 4);
    munit_assert_string_equal(l.items[0].location, "/u/Library/Application Support/Outil");
    munit_assert_string_equal(l.items[1].location, "/u/Library/LaunchAgents/x.plist");
    munit_assert_string_equal(l.items[3].location, "C:\\Users\\u\\PROJETS2\\x");

    kd_scan_options quick = {true, NULL, 0};
    kd_leftovers_filter(&l, &quick);
    munit_assert_size(l.count, ==, 2); /* ni LaunchAgent ni clé de registre */
    munit_assert_int(l.items[0].role, ==, KD_ROLE_DATA);
    munit_assert_int(l.items[1].role, ==, KD_ROLE_PREFERENCES);
    for (size_t i = 0; i < l.count; i++) {
        free(l.items[i].location);
    }
    free(l.items);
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
    {"/leftovers/filter", test_leftovers_filter, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/leftovers/real", test_leftovers_real, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/plan/build", test_plan_build, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/plan/roundtrip", test_plan_roundtrip, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/delete/never-follows", test_delete_never_follows, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/delete/refuses-redirected-parent", test_delete_refuses_redirected_parent, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/db/journal", test_db_journal, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
};

static const MunitSuite suite = {"/kondo", tests, NULL, 1, MUNIT_SUITE_OPTION_NONE};

int main(int argc, char *argv[])
{
    return munit_suite_main(&suite, NULL, argc, argv);
}
