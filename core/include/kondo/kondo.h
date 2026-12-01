// SPDX-License-Identifier: GPL-3.0-only
// libkondo : le cœur de Kondo, en C pur, sans GTK ni GLib (ADR-016, ADR-029).
//
// Règles de l'API :
// - toutes les chaînes sont en UTF-8 ;
// - chaque fonction faillible renvoie un kd_status, le détail se lit avec kd_last_error() ;
// - les fonctions longues sont synchrones et acceptent un drapeau d'annulation ;
// - le cœur ne crée aucun thread.
#ifndef KONDO_H
#define KONDO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------- Erreurs ---------- */

typedef enum {
    KD_OK = 0,
    KD_ERR_IO,
    KD_ERR_NOMEM,
    KD_ERR_DB,
    KD_ERR_NOT_FOUND,
    KD_ERR_CANCELLED,
    KD_ERR_INVALID,
} kd_status;

/* Message de la dernière erreur du thread appelant (jamais NULL). */
const char *kd_last_error(void);

/* ---------- Inventaire (F1) ---------- */

typedef enum {
    KD_SOURCE_WINDOWS, /* programme Win32 déclaré dans le registre */
    KD_SOURCE_MAC,     /* application .app de /Applications ou ~/Applications */
} kd_source;

typedef struct {
    char *id;               /* clé stable, unique dans l'inventaire */
    char *name;
    char *publisher;        /* NULL si inconnu */
    char *version;          /* NULL si inconnue */
    char *location;         /* dossier d'installation ou bundle ; NULL si inconnu */
    char *icon;             /* Windows : « chemin,index » ; macOS : chemin du bundle */
    char *bundle_id;        /* macOS : identifiant du bundle ; NULL sinon */
    kd_source source;
    int64_t declared_size;  /* octets, -1 si inconnue (estimation de l'OS) */
    int64_t install_date;   /* secondes Unix, 0 si inconnue */
    int64_t last_used;      /* secondes Unix, 0 si inconnue */
    bool is_system;         /* composant système masqué par défaut (F1.6) */
} kd_app;

typedef struct {
    kd_app *apps;
    size_t count;
} kd_inventory;

/* Lit la liste des logiciels installés. À libérer avec kd_inventory_free. */
kd_status kd_inventory_load(kd_inventory **out);
void kd_inventory_free(kd_inventory *inv);

/* ---------- Tailles réelles (F1.5) ---------- */

/* Somme des tailles des fichiers sous `path`, sans jamais suivre un lien ni une
 * jonction. `cancel` peut être NULL ; s'il passe à non zéro, renvoie
 * KD_ERR_CANCELLED. */
kd_status kd_size_measure(const char *path, int64_t *out_bytes, const volatile int *cancel);

/* Empreinte du logiciel : change quand il est mis à jour ou modifié.
 * `out` reçoit 16 caractères hexadécimaux et un zéro final. */
kd_status kd_app_fingerprint(const kd_app *app, char out[17]);

/* ---------- Restes (F3) ---------- */

typedef enum {
    KD_LEFTOVER_FILE,
    KD_LEFTOVER_DIR,
    KD_LEFTOVER_REGISTRY, /* clé de registre (Windows) */
    KD_LEFTOVER_SERVICE,  /* service (Windows) */
    KD_LEFTOVER_TASK,     /* tâche planifiée (Windows) */
    KD_LEFTOVER_SHORTCUT, /* raccourci du menu Démarrer ou du bureau (Windows) */
    KD_LEFTOVER_LAUNCHD,  /* LaunchAgent ou LaunchDaemon (macOS) */
    KD_LEFTOVER_DOCK,     /* icône du Dock (macOS) */
    KD_LEFTOVER_RECEIPT,  /* reçu de paquet .pkg (macOS) */
} kd_leftover_kind;

/* À quoi sert le reste : l'interface en tire sa description. */
typedef enum {
    KD_ROLE_APP,          /* dossier d'installation ou bundle de l'app */
    KD_ROLE_DATA,         /* données de l'application */
    KD_ROLE_CACHE,
    KD_ROLE_PREFERENCES,
    KD_ROLE_LOGS,
    KD_ROLE_CONTAINER,    /* conteneur d'app sandboxée (macOS) */
    KD_ROLE_STATE,        /* état des fenêtres (macOS) */
    KD_ROLE_SHORTCUT,
    KD_ROLE_SERVICE,
    KD_ROLE_TASK,
    KD_ROLE_REGISTRY,
    KD_ROLE_UNINSTALL,    /* entrée de la liste des programmes installés */
    KD_ROLE_STARTUP,      /* lancement automatique (LaunchAgent, LaunchDaemon) */
    KD_ROLE_HELPER,       /* outil d'aide privilégié (macOS) */
    KD_ROLE_RECEIPT,
    KD_ROLE_DOCK,
    KD_ROLE_OTHER,
} kd_leftover_role;

typedef enum {
    KD_CONFIDENCE_SAFE,      /* supprimé automatiquement, non listé, inscrit au journal */
    KD_CONFIDENCE_PROBABLE,  /* listé et coché par défaut */
    KD_CONFIDENCE_UNCERTAIN, /* listé, décoché par défaut */
} kd_confidence;

typedef struct {
    kd_leftover_kind kind;
    kd_leftover_role role;
    kd_confidence confidence;
    char *location;   /* chemin, clé de registre, nom de service ou de tâche */
    int64_t size;     /* octets ; -1 si sans objet (clé, service…) */
    int64_t files;    /* fichiers contenus (dossier), 1 sinon */
    bool personal;    /* données personnelles : gardées par défaut (F4.2) */
    bool needs_admin; /* suppression soumise aux droits administrateur */
} kd_leftover;

typedef struct {
    kd_leftover *items;
    size_t count;
} kd_leftovers;

/* Cherche et classe les restes du logiciel `inv->apps[index]` (F3.1 à F3.3).
 * Lecture seule : rien n'est modifié. Un reste qui correspond aussi à un autre
 * logiciel de l'inventaire n'est jamais proposé. */
kd_status kd_leftovers_find(const kd_inventory *inv, size_t index, kd_leftovers **out, const volatile int *cancel);
void kd_leftovers_free(kd_leftovers *leftovers);

/* ---------- Icônes (F1.4) ---------- */

typedef struct {
    int width;
    int height;
    uint8_t *rgba; /* RGBA 8 bits, alpha prémultiplié, width * height * 4 octets */
} kd_image;

/* Icône du logiciel, au plus près de `size` pixels de côté. */
kd_status kd_app_icon(const kd_app *app, int size, kd_image *out);
void kd_image_free(kd_image *img);

/* ---------- Recherche et tri (F2.1, F2.2) ---------- */

/* Vrai si `query` est une sous-chaîne du nom ou de l'éditeur, sans tenir compte
 * de la casse ni des accents. Une requête vide correspond à tout. */
bool kd_app_matches(const kd_app *app, const char *query);

/* Recopie `in` en minuscules sans accents dans `out` (taille `cap`, zéro final). */
void kd_fold(const char *in, char *out, size_t cap);

typedef enum {
    KD_SORT_NAME,
    KD_SORT_SIZE,
    KD_SORT_PUBLISHER,
    KD_SORT_INSTALL_DATE,
    KD_SORT_LAST_USED,
} kd_sort_key;

/* Comparaison croissante. Pour KD_SORT_SIZE, `size_a` et `size_b` sont les
 * tailles à comparer (mesurées ou estimées, -1 si inconnues). Les valeurs
 * inconnues sont toujours rangées en dernier par l'appelant. */
int kd_app_compare(const kd_app *a, const kd_app *b, kd_sort_key key, int64_t size_a, int64_t size_b);

/* ---------- Base locale (ADR-011, ADR-024) ---------- */

typedef struct kd_db kd_db;

/* Dossier des données de Kondo, créé au besoin. À libérer avec free(). */
kd_status kd_data_dir(char **out);

/* Ouvre la base du dossier de données (kondo.db). */
kd_status kd_db_open_default(kd_db **out);
kd_status kd_db_open(const char *path, kd_db **out);
void kd_db_close(kd_db *db);

/* Taille mesurée en cache. KD_ERR_NOT_FOUND si absente ou si l'empreinte diffère. */
kd_status kd_db_size_get(kd_db *db, const char *app_id, const char *fingerprint, int64_t *out);
kd_status kd_db_size_put(kd_db *db, const char *app_id, const char *fingerprint, int64_t size);

/* Paramètres persistants. kd_db_setting_get renvoie KD_ERR_NOT_FOUND si absent ;
 * la valeur est à libérer avec free(). */
kd_status kd_db_setting_get(kd_db *db, const char *key, char **out);
kd_status kd_db_setting_set(kd_db *db, const char *key, const char *value);

#ifdef __cplusplus
}
#endif

#endif /* KONDO_H */
