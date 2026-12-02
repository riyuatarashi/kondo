// SPDX-License-Identifier: GPL-3.0-only
// Écran de simulation (maquette 07, F6.1, F6.2) : ce que Kondo ferait, sans
// rien modifier.
#pragma once

#include <gtk/gtk.h>

#include "kondo-item.h"

G_BEGIN_DECLS

typedef struct _KondoSimulation KondoSimulation;

typedef void (*KondoSimulationFn)(gpointer data);

KondoSimulation *kondo_simulation_new(KondoSimulationFn back, KondoSimulationFn uninstall, gpointer data);
void kondo_simulation_free(KondoSimulation *self);

GtkWidget *kondo_simulation_get_content(KondoSimulation *self);
GtkWidget *kondo_simulation_get_header_start(KondoSimulation *self);

/* Affiche le plan `plan` (pris) pour les logiciels `items` du lot. */
void kondo_simulation_set_plan(KondoSimulation *self, kd_plan *plan, GPtrArray *items);

/* Texte de la vue technique complète, pour l'export (à libérer). */
char *kondo_simulation_report(KondoSimulation *self);

G_END_DECLS
