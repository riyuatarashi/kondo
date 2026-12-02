// SPDX-License-Identifier: GPL-3.0-only
// Exécution d'un lot : confirmation et droits (maquette 03), progression
// (maquette 04), ticket de caisse (maquette 05). F4, F5, F7.1.
#pragma once

#include <gtk/gtk.h>

#include "kondo-item.h"

G_BEGIN_DECLS

typedef struct _KondoRun KondoRun;

typedef void (*KondoRunFn)(gpointer data);

/* `started` : le lot démarre (afficher la progression) ; `finished` : le
 * ticket est refermé (revenir à la liste et relire l'inventaire). Les
 * fenêtres modales s'affichent dans `overlay`, au-dessus de `background`,
 * rendu inactif pendant ce temps. */
KondoRun *kondo_run_new(KondoRunFn started, KondoRunFn finished, gpointer data, GtkOverlay *overlay,
                        GtkWidget *background);
void kondo_run_free(KondoRun *self);

GtkWidget *kondo_run_get_content(KondoRun *self);

/* Vrai pendant l'exécution d'un lot. */
gboolean kondo_run_is_busy(KondoRun *self);

/* Montre la confirmation pour `plan` (pris) et, si elle est acceptée, lance
 * le lot. `items` : les logiciels du lot (références prises). */
void kondo_run_confirm(KondoRun *self, GtkWindow *parent, kd_plan *plan, GPtrArray *items);

/* Captures de développement : remplit la progression (et le ticket) avec des
 * événements simulés, sans exécuter la moindre opération. */
void kondo_run_demo(KondoRun *self, GPtrArray *items, gboolean ticket);

G_END_DECLS
