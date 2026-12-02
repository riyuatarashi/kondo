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

/* Base locale (définie plus bas). */
typedef struct kd_db kd_db;

/* ---------- Erreurs ---------- */

typedef enum {
    KD_OK = 0,
    KD_ERR_IO,
    KD_ERR_NOMEM,
    KD_ERR_DB,
    KD_ERR_NOT_FOUND,
    KD_ERR_CANCELLED,
    KD_ERR_INVALID,
    KD_ERR_BUSY,     /* app toujours ouverte (F4.6) */
    KD_ERR_REFUSED,  /* opération refusée par les garde-fous (ADR-030) */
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
    char *uninstaller;      /* Windows : commande de désinstallation déclarée ; NULL sinon */
    char *msi_product;      /* Windows : code produit {GUID} d'un paquet MSI ; NULL sinon */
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

/* Réglages de l'utilisateur appliqués aux restes trouvés (F3.4, F3.5). */
typedef struct {
    bool quick;                      /* Rapide : dossiers de l'app, données, caches et préférences seulement */
    const char *const *excluded_dirs; /* dossiers jamais proposés */
    size_t excluded_count;
} kd_scan_options;

/* Retire des restes ceux que les réglages écartent : en mode Rapide, tout ce
 * qui n'est ni l'app, ni ses données, caches, préférences ou journaux ; tout
 * chemin situé dans un dossier exclu, ou qui en contient un. Le processus
 * administrateur garde l'analyse complète : un plan réduit reste accepté. */
void kd_leftovers_filter(kd_leftovers *leftovers, const kd_scan_options *options);

/* ---------- Plan d'un lot (F4, F6, ADR-030) ---------- */

typedef enum {
    KD_OP_QUIT_APP,         /* fermer l'app si elle est ouverte (F4.6) */
    KD_OP_RUN_UNINSTALLER,  /* désinstalleur officiel (F4.1) */
    KD_OP_DELETE_PATH,      /* fichier ou dossier, sans suivre les liens (F5.5) */
    KD_OP_DELETE_REGKEY,    /* clé de registre, sauvegardée avant (F7.2) */
    KD_OP_DELETE_SERVICE,   /* arrêt puis suppression d'un service */
    KD_OP_DELETE_TASK,      /* tâche planifiée */
    KD_OP_DELETE_LAUNCHD,   /* arrêt puis suppression d'un LaunchAgent ou LaunchDaemon, sauvegardé avant */
    KD_OP_REMOVE_DOCK,      /* retrait de l'icône du Dock, préférences sauvegardées avant */
    KD_OP_FORGET_RECEIPT,   /* oubli d'un reçu de paquet */
} kd_op_kind;

/* Confiance dans un désinstalleur (F5.4). */
typedef enum {
    KD_TRUST_NONE,      /* sans objet */
    KD_TRUST_SIGNED,    /* signé, signataire cohérent avec l'éditeur : autorisation groupée */
    KD_TRUST_UNSIGNED,  /* non signé : demande de droits séparée (orange) */
    KD_TRUST_MISMATCH,  /* signé par un autre éditeur : confirmation explicite (rouge) */
} kd_trust;

typedef struct {
    kd_op_kind kind;
    size_t app;        /* index dans l'inventaire du processus qui a construit le plan */
    char *app_id;      /* identifiant stable du logiciel (kd_app.id), pour la revérification */
    char *target;      /* chemin, clé, service, tâche, commande du désinstalleur */
    char *detail;      /* signataire, identifiant… ; NULL si sans objet */
    int64_t size;      /* octets libérés attendus ; -1 si sans objet */
    int64_t files;     /* fichiers concernés */
    bool needs_admin;
    kd_trust trust;
    int timeout_min;   /* désinstalleur : délai maximal en minutes, 0 pour 10 (F4.1) */
} kd_op;

typedef struct {
    kd_op *ops;
    size_t count;
} kd_plan;

/* Restes retenus pour un logiciel : `checked[i]` dit si `leftovers->items[i]`
 * est supprimé (les restes sûrs le sont toujours). */
typedef struct {
    size_t app;
    const kd_leftovers *leftovers;
    const bool *checked;
} kd_plan_input;

/* Construit le plan d'un lot, logiciel par logiciel (F4.5) : fermeture de
 * l'app, désinstalleur officiel, puis restes. Vérifie la signature des
 * désinstalleurs (F5.4). Lecture seule. */
kd_status kd_plan_build(const kd_inventory *inv, const kd_plan_input *inputs, size_t count, kd_plan **out);
void kd_plan_free(kd_plan *plan);

/* Sérialisation du plan pour le processus administrateur (ADR-030) : une
 * opération par ligne, champs séparés par des tabulations. */
char *kd_plan_serialize(const kd_plan *plan);
kd_status kd_plan_parse(const char *text, kd_plan **out);

/* ---------- Exécution d'un lot (F4, F5.5, F7.2, ADR-030) ---------- */

/* Compte rendu d'une opération, pour le volet « Actions en direct » (F4.7) et
 * le journal (F7.2). `freed` : octets supprimés depuis le dernier appel. */
typedef void (*kd_report_fn)(const kd_op *op, const char *action, const char *location, int64_t freed,
                             void *user);

/* Revérification des opérations (ADR-030) : une opération n'est acceptée que
 * si sa cible fait partie des restes que l'analyse retrouve pour son logiciel,
 * ou si c'est le dossier ou le désinstalleur que l'inventaire lui rattache.
 * Le validateur garde l'analyse de chaque logiciel en mémoire. */
typedef struct kd_validator kd_validator;
kd_status kd_validator_new(const kd_inventory *inv, kd_validator **out);
/* Renvoie l'index du logiciel dans l'inventaire si l'opération est acceptée,
 * (size_t)-1 sinon. */
size_t kd_validator_check(kd_validator *v, const kd_op *op, const volatile int *cancel);
void kd_validator_free(kd_validator *v);

/* Sauvegarde ce que l'opération va supprimer (clé de registre, préférences,
 * définition de service…) dans `backup_dir` (ADR-028). Sans objet : KD_OK. */
kd_status kd_op_backup(const kd_op *op, const char *backup_dir);

/* Exécute une opération, sans jamais suivre un lien (F5.5). `report` peut
 * être NULL. KD_ERR_BUSY : l'app est toujours ouverte (F4.6). */
kd_status kd_op_execute(const kd_op *op, const kd_app *app, kd_report_fn report, void *user,
                        const volatile int *cancel);

/* Fermeture forcée d'une app restée ouverte après les demandes polies (F4.6). */
kd_status kd_app_force_quit(const char *location);

/* Durcit le processus qui supprime : RedirectionGuard sous Windows 11 (F5.5). */
void kd_harden_process(void);

typedef enum {
    KD_END_NOTHING,
    KD_END_QUIT,      /* fermer Kondo : géré par l'interface */
    KD_END_SLEEP,
    KD_END_RESTART,
    KD_END_SHUTDOWN,
} kd_end_action;

/* Veille, redémarrage ou arrêt de la machine (F4.10). */
kd_status kd_end_action_run(kd_end_action action);

/* ---------- Processus administrateur (F5.1, ADR-026, ADR-030) ---------- */

typedef struct kd_admin kd_admin;

/* Ouvre le canal vers le processus administrateur, une fois pour le lot :
 * Windows : contrôle de compte puis kondo-helper ; macOS : Touch ID ou mot de
 * passe, puis service SMAppService. KD_ERR_CANCELLED si l'utilisateur refuse. */
kd_status kd_admin_open(kd_admin **out);
/* Fait exécuter une opération par le processus administrateur, qui la
 * revérifie d'abord. `freed` reçoit les octets supprimés. */
kd_status kd_admin_execute(kd_admin *admin, const kd_op *op, kd_report_fn report, void *user, int64_t *freed);
/* Redémarrage ou arrêt par le processus administrateur (macOS, F4.10). */
kd_status kd_admin_end_action(kd_admin *admin, kd_end_action action);
void kd_admin_close(kd_admin *admin);

/* Service administrateur macOS (ADR-026) ; sans objet sous Windows. */
typedef enum {
    KD_SERVICE_ENABLED,
    KD_SERVICE_REQUIRES_APPROVAL,
    KD_SERVICE_NOT_REGISTERED,
    KD_SERVICE_UNAVAILABLE, /* Kondo n'est pas lancé depuis son bundle signé */
} kd_service_status;

kd_service_status kd_admin_service_status(void);
kd_status kd_admin_service_register(void);
kd_status kd_admin_service_unregister(void);
/* Ouvre Réglages Système > Général > Ouverture et extensions. */
void kd_admin_open_approval_settings(void);

/* ---------- Côté processus administrateur ---------- */

typedef struct kd_helper kd_helper;
/* État du processus administrateur : inventaire et revérification. */
kd_status kd_helper_new(kd_helper **out);
/* Revérifie puis exécute une opération sérialisée (une ligne de plan). */
kd_status kd_helper_execute(kd_helper *helper, const char *line, kd_report_fn report, void *user, int64_t *freed);
void kd_helper_free(kd_helper *helper);

/* ---------- Journal et fichier d'étapes (F4.8, F7.2, ADR-003) ---------- */

kd_status kd_db_batch_begin(kd_db *db, int64_t *batch_id);
kd_status kd_db_batch_end(kd_db *db, int64_t batch_id, const char *status, int64_t freed);
/* Intention écrite avant l'action, résultat écrit après (ADR-003). */
kd_status kd_db_step_begin(kd_db *db, int64_t batch_id, size_t seq, const kd_op *op, int64_t *step_id);
kd_status kd_db_step_end(kd_db *db, int64_t step_id, const char *state, const char *message);
kd_status kd_db_log(kd_db *db, int64_t batch_id, const char *app, const char *action, const char *location,
                    int64_t size, const char *result);
/* Dossier du lot (sauvegardes), créé au besoin, sous le dossier de données. */
kd_status kd_batch_dir(int64_t batch_id, char **out);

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
