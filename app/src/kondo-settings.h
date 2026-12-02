// SPDX-License-Identifier: GPL-3.0-only
// Écran des paramètres (maquette 08, F8.5).
#pragma once

#include <gtk/gtk.h>
#include <kondo/kondo.h>

G_BEGIN_DECLS

typedef struct _KondoSettings KondoSettings;

typedef void (*KondoSettingsFn)(gpointer data);

/* `apps` : modèle des KondoItem de l'inventaire, pour proposer les éditeurs et
 * les logiciels détectés. `changed` est appelé après chaque réglage modifié ;
 * `rescue` ouvre le menu de secours. */
KondoSettings *kondo_settings_new(kd_db *db, GListModel *apps, KondoSettingsFn back, KondoSettingsFn changed,
                                  KondoSettingsFn rescue, gpointer data);
void kondo_settings_free(KondoSettings *self);

GtkWidget *kondo_settings_get_content(KondoSettings *self);
GtkWidget *kondo_settings_get_header_start(KondoSettings *self);

/* Relit les réglages et l'état du service administrateur, avant affichage. */
void kondo_settings_refresh(KondoSettings *self);

G_END_DECLS
