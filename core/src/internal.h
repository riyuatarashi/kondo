// SPDX-License-Identifier: GPL-3.0-only
// En-tête interne de libkondo : outils communs et interface de la couche système.
#ifndef KONDO_INTERNAL_H
#define KONDO_INTERNAL_H

#include "kondo/kondo.h"

/* Enregistre le message d'erreur du thread et renvoie `status`. */
kd_status kd_fail(kd_status status, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

char *kd_strdup(const char *s);          /* NULL reste NULL */
void kd_app_clear(kd_app *app);

/* Tableau extensible de kd_app, pour les couches système. */
typedef struct {
    kd_app *items;
    size_t count;
    size_t cap;
} kd_app_list;

/* Ajoute une copie superficielle de `app` (la liste prend les chaînes). */
kd_status kd_app_list_push(kd_app_list *list, const kd_app *app);

/* Candidat à l'analyse des restes, fourni par la couche système et classé
 * par la partie commune (common/leftovers.c). */
typedef struct {
    kd_leftover_kind kind;
    kd_leftover_role role;
    char *location;   /* chemin complet, clé, nom de service ou de tâche */
    char *name;       /* nom comparé (dernier élément, sans extension) */
    char *parent;     /* élément parent (souvent l'éditeur) ; NULL si racine */
    char *target;     /* programme lancé (service, tâche, raccourci) ; NULL sinon */
    bool needs_admin;
    bool has_documents; /* conteneur macOS dont Data/Documents n'est pas vide */
    bool owned;       /* rattaché à l'app par le système (désinstalleur, Dock…) */
    bool weak;        /* emplacement peu fiable (dossiers cachés du dossier
                         personnel, souvent à des outils en ligne de commande) :
                         jamais mieux qu'« Incertain » */
} kd_candidate;

typedef struct {
    kd_candidate *items;
    size_t count;
    size_t cap;
} kd_candidate_list;

/* Ajoute un candidat (les chaînes sont copiées). */
kd_status kd_candidate_add(kd_candidate_list *list, kd_leftover_kind kind, kd_leftover_role role,
                           const char *location, const char *name, const char *parent);
void kd_candidate_list_clear(kd_candidate_list *list);

/* Classe des candidats déjà collectés pour `inv->apps[index]` : c'est le cœur
 * de kd_leftovers_find, exposé pour les tests. */
kd_status kd_leftovers_classify(const kd_inventory *inv, size_t index, const kd_candidate_list *candidates,
                                kd_leftovers **out, const volatile int *cancel);

/* ---------- Couche système (une implémentation par OS, ADR-029) ---------- */

/* Logiciels bruts, avant dédoublonnage. */
kd_status kd_sys_inventory(kd_app_list *out);

/* Taille d'une arborescence et nombre de fichiers (`files` peut être NULL),
 * sans suivre les liens. */
kd_status kd_sys_size(const char *path, int64_t *out, int64_t *files, const volatile int *cancel);

/* Date de modification d'un chemin (secondes Unix). */
kd_status kd_sys_mtime(const char *path, int64_t *out);

/* Icône d'un logiciel. */
kd_status kd_sys_icon(const kd_app *app, int size, kd_image *out);

/* Dossier de données (ADR-024), créé au besoin. */
kd_status kd_sys_data_dir(char **out);

/* Candidats aux restes de `app` : entrées des emplacements connus du système,
 * plus les éléments que le système rattache directement à l'app. */
kd_status kd_sys_candidates(const kd_app *app, kd_candidate_list *out, const volatile int *cancel);

/* Confiance dans le désinstalleur de `app` (F5.4) ; `signer` reçoit le nom du
 * signataire (à libérer), ou NULL. Sans désinstalleur : KD_TRUST_NONE. */
kd_trust kd_sys_uninstaller_trust(const kd_app *app, char **signer);

/* Vrai si supprimer `path` demande les droits administrateur. */
bool kd_sys_path_needs_admin(const char *path);

/* Crée un dossier s'il n'existe pas (le parent doit exister). */
kd_status kd_sys_make_dir(const char *path);

/* Opération qui supprime un reste de ce type (plan.c). */
kd_op_kind kd_op_kind_for(const kd_leftover *l);

/* ---------- Exécution (couche système, ADR-030) ---------- */

bool kd_sys_path_exists(const char *path);
/* Suppression sans jamais suivre un lien ni une jonction : un lien est
 * supprimé lui-même, jamais sa cible ; le chemin réel du parent est vérifié
 * avant de toucher à quoi que ce soit (F5.5). */
kd_status kd_sys_delete_path(const char *path, const kd_op *op, kd_report_fn report, void *user,
                             const volatile int *cancel);
kd_status kd_sys_delete_regkey(const char *key);
kd_status kd_sys_delete_service(const char *name);
kd_status kd_sys_delete_task(const char *name);
kd_status kd_sys_delete_launchd(const char *plist);
kd_status kd_sys_remove_dock(const char *app_path);
kd_status kd_sys_forget_receipt(const char *receipt);
/* Lance le désinstalleur et attend la fin de tous ses processus (F4.1). Avec
 * `elevate` dans un processus sans droits : demande de droits séparée (F5.4). */
/* `timeout_min` : délai maximal en minutes (10 si 0). */
kd_status kd_sys_run_uninstaller(const kd_app *app, const char *command, bool elevate, int timeout_min,
                                  const volatile int *cancel);
/* Demande polie de fermeture (F4.6) ; KD_ERR_BUSY si l'app reste ouverte. */
kd_status kd_sys_quit_app(const char *location, const char *bundle_id);
kd_status kd_sys_force_quit(const char *location);
kd_status kd_sys_backup_regkey(const char *key, const char *file);
kd_status kd_sys_backup_service(const char *name, const char *file);
kd_status kd_sys_backup_task(const char *name, const char *file);
kd_status kd_sys_backup_dock(const char *dir);
kd_status kd_sys_copy_file(const char *src, const char *dst);
kd_status kd_sys_end_action(kd_end_action action);
void kd_sys_harden(void);

/* Séparateur de chemin du système. */
#ifdef _WIN32
#define KD_SEP '\\'
#else
#define KD_SEP '/'
#endif

#endif /* KONDO_INTERNAL_H */
