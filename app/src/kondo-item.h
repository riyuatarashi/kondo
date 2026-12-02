// SPDX-License-Identifier: GPL-3.0-only
// Un logiciel dans la liste : les données du cœur, plus l'état de l'interface.
#pragma once

#include <gtk/gtk.h>

#include "kondo/kondo.h"

G_BEGIN_DECLS

/* Inventaire partagé : chaque élément en garde une référence, pour que les
 * données du cœur restent valides tant qu'un élément existe. */
typedef struct _KondoInventory KondoInventory;
KondoInventory *kondo_inventory_new(kd_inventory *inv);
KondoInventory *kondo_inventory_ref(KondoInventory *self);
void kondo_inventory_unref(KondoInventory *self);
const kd_inventory *kondo_inventory_get(KondoInventory *self);

#define KONDO_TYPE_ITEM (kondo_item_get_type())
G_DECLARE_FINAL_TYPE(KondoItem, kondo_item, KONDO, ITEM, GObject)

KondoItem *kondo_item_new(KondoInventory *inventory, const kd_app *app);
const kd_app *kondo_item_get_app(KondoItem *self);

/* Taille mesurée si connue, sinon estimation de l'OS, sinon -1. */
gint64 kondo_item_get_size(KondoItem *self);
gboolean kondo_item_is_estimate(KondoItem *self);
void kondo_item_set_measured_size(KondoItem *self, gint64 size);

gboolean kondo_item_get_selected(KondoItem *self);
void kondo_item_set_selected(KondoItem *self, gboolean selected);

GdkPaintable *kondo_item_get_icon(KondoItem *self);
void kondo_item_set_icon(KondoItem *self, GdkPaintable *icon);

/* ---------- Analyse des restes (F2.4, F3) ---------- */

typedef enum {
    KONDO_ANALYSIS_NONE,
    KONDO_ANALYSIS_RUNNING,
    KONDO_ANALYSIS_DONE,
    KONDO_ANALYSIS_FAILED,
} KondoAnalysisState;

/* Choix pour les données personnelles du logiciel (F4.2). */
typedef enum {
    KONDO_PERSONAL_DEFAULT, /* réglage de l'éditeur (paramètres, F4.2) */
    KONDO_PERSONAL_KEEP,
    KONDO_PERSONAL_DELETE,
} KondoPersonalChoice;

const kd_inventory *kondo_item_get_inventory(KondoItem *self);
size_t kondo_item_get_index(KondoItem *self);

/* La propriété « analysis » est notifiée à chaque changement d'état. */
KondoAnalysisState kondo_item_get_analysis_state(KondoItem *self);
void kondo_item_set_analysis_running(KondoItem *self);
/* Prend `leftovers` ; coche par défaut les restes sûrs et probables, hors
 * données personnelles, et laisse les incertains décochés (F3.2). */
void kondo_item_set_leftovers(KondoItem *self, kd_leftovers *leftovers);
void kondo_item_set_analysis_failed(KondoItem *self, const char *message);
const char *kondo_item_get_analysis_error(KondoItem *self);
const kd_leftovers *kondo_item_get_leftovers(KondoItem *self);

gboolean kondo_item_get_checked(KondoItem *self, guint index);
void kondo_item_set_checked(KondoItem *self, guint index, gboolean checked);
gboolean kondo_item_has_personal(KondoItem *self);

KondoPersonalChoice kondo_item_get_personal_choice(KondoItem *self);
void kondo_item_set_personal_choice(KondoItem *self, KondoPersonalChoice choice);

/* Réglage des paramètres pour l'éditeur du logiciel (KondoDataChoice :
 * garder, supprimer ou demander), suivi par KONDO_PERSONAL_DEFAULT. */
int kondo_item_get_publisher_data(KondoItem *self);
void kondo_item_set_publisher_data(KondoItem *self, int choice);

G_END_DECLS
