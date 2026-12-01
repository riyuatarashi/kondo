// SPDX-License-Identifier: GPL-3.0-only
// Fenêtre principale : liste des logiciels (maquette 01).
#pragma once

#include <gtk/gtk.h>

#include "kondo/kondo.h"

G_BEGIN_DECLS

#define KONDO_TYPE_WINDOW (kondo_window_get_type())
G_DECLARE_FINAL_TYPE(KondoWindow, kondo_window, KONDO, WINDOW, GtkApplicationWindow)

/* `db` reste la propriété de l'appelant et doit vivre plus longtemps que la fenêtre. */
KondoWindow *kondo_window_new(GtkApplication *app, kd_db *db);

G_END_DECLS
