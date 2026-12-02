// SPDX-License-Identifier: GPL-3.0-only
// Écran de revue de la corbeille (maquette 02, F2.4, F3, F4.2).
#pragma once

#include <gtk/gtk.h>

#include "kondo-item.h"

G_BEGIN_DECLS

typedef struct _KondoReview KondoReview;

typedef void (*KondoReviewRemoveFn)(KondoItem *item, gpointer data);
typedef void (*KondoReviewBackFn)(gpointer data);

/* `simulate` et `uninstall` reçoivent `data` quand l'utilisateur clique sur
 * « Simuler sans rien supprimer » ou « Désinstaller ». */
KondoReview *kondo_review_new(KondoReviewRemoveFn remove, KondoReviewBackFn back, KondoReviewBackFn simulate,
                              KondoReviewBackFn uninstall, gpointer data);
void kondo_review_free(KondoReview *self);

/* Contenu de l'écran, et les deux parties de la barre de titre. */
GtkWidget *kondo_review_get_content(KondoReview *self);
GtkWidget *kondo_review_get_header_start(KondoReview *self);
GtkWidget *kondo_review_get_header_end(KondoReview *self);

/* Remplit la revue avec les logiciels de la corbeille (les références sont prises). */
void kondo_review_set_items(KondoReview *self, GPtrArray *items);
void kondo_review_remove_item(KondoReview *self, KondoItem *item);
guint kondo_review_get_n_items(KondoReview *self);
/* Logiciels de la revue, dans l'ordre affiché (non possédés). */
GPtrArray *kondo_review_get_items(KondoReview *self);
/* Vrai quand toutes les analyses sont terminées. */
gboolean kondo_review_is_ready(KondoReview *self);

G_END_DECLS
