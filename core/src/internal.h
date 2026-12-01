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

/* ---------- Couche système (une implémentation par OS, ADR-029) ---------- */

/* Logiciels bruts, avant dédoublonnage. */
kd_status kd_sys_inventory(kd_app_list *out);

/* Taille d'une arborescence, sans suivre les liens. */
kd_status kd_sys_size(const char *path, int64_t *out, const volatile int *cancel);

/* Date de modification d'un chemin (secondes Unix). */
kd_status kd_sys_mtime(const char *path, int64_t *out);

/* Icône d'un logiciel. */
kd_status kd_sys_icon(const kd_app *app, int size, kd_image *out);

/* Dossier de données (ADR-024), créé au besoin. */
kd_status kd_sys_data_dir(char **out);

#endif /* KONDO_INTERNAL_H */
