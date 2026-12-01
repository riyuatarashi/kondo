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

G_END_DECLS
