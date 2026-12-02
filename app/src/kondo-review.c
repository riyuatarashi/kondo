// SPDX-License-Identifier: GPL-3.0-only
// Écran de revue de la corbeille (maquette 02, tranche 2) : restes analysés,
// classés et cochés selon leur niveau de confiance. Rien n'est supprimé ici.
#include "kondo-review.h"

#include <glib/gi18n.h>

#include "format.h"
#include "prefs.h"

enum {
    SAFE_DETAIL_MAX = 200, /* éléments sûrs affichés dans « Voir le détail » */
};

typedef struct _Card Card;

struct _KondoReview {
    GtkWidget *content;
    GtkWidget *scroller;
    GtkWidget *uncertain_slot; /* accueille la carte « éléments à vérifier » */
    GtkWidget *cards_box;
    GtkWidget *pending_box;
    GtkWidget *pending_label;
    GtkWidget *total_label;
    GtkWidget *uninstall_label;
    GtkWidget *simulate_button;
    GtkWidget *uninstall_button;

    GtkWidget *header_start;
    GtkWidget *title_label;
    GtkWidget *header_end;
    GtkWidget *modes[3];

    GPtrArray *items; /* KondoItem* possédés */
    GPtrArray *cards; /* Card* possédées */
    int global_mode;  /* 0 : selon l'éditeur ; 1 : tout garder ; 2 : tout supprimer */
    gboolean syncing;
    guint rebuild_source;

    KondoReviewRemoveFn remove;
    KondoReviewBackFn back;
    KondoReviewBackFn simulate;
    KondoReviewBackFn uninstall;
    gpointer data;
};

struct _Card {
    KondoReview *review;
    KondoItem *item;
    GtkWidget *frame;
    GtkWidget *size_label;
    GtkWidget *group_check;
    GtkWidget *group_label;
    GtkWidget *group_size;
    gulong analysis_handler;
    gulong icon_handler;
    gboolean probable_open;
    gboolean safe_open;
    gboolean dirty; /* à reconstruire au prochain passage */
};

static void update_totals(KondoReview *self);
static void rebuild_uncertain(KondoReview *self);
static void card_rebuild(Card *card);
static void schedule_rebuild(KondoReview *self);

/* ---------- Mise en forme ---------- */

static char *format_size_or_dash(gint64 size)
{
    return size >= 0 ? kondo_format_size(size) : g_strdup("—");
}

static char *display_location(const kd_leftover *l)
{
    switch (l->kind) {
    case KD_LEFTOVER_DOCK:
        return g_strdup(_("Icône du Dock"));
    case KD_LEFTOVER_SERVICE:
        return g_strdup_printf(_("Service « %s »"), l->location);
    case KD_LEFTOVER_TASK:
        return g_strdup_printf(_("Tâche planifiée %s"), l->location);
    case KD_LEFTOVER_RECEIPT: {
        g_autofree char *base = g_path_get_basename(l->location);
        char *dot = g_str_has_suffix(base, ".plist") ? strrchr(base, '.') : NULL;
        if (dot != NULL) {
            *dot = '\0';
        }
        return g_strdup_printf(_("Reçu d’installation %s"), base);
    }
    default:
        return kondo_shorten_path(l->location);
    }
}

static const char *role_text(kd_leftover_role role)
{
    switch (role) {
    case KD_ROLE_APP:
        return _("L’application elle-même");
    case KD_ROLE_DATA:
        return _("Données de l’application");
    case KD_ROLE_CACHE:
        return _("Caches");
    case KD_ROLE_PREFERENCES:
        return _("Préférences");
    case KD_ROLE_LOGS:
        return _("Journaux");
    case KD_ROLE_CONTAINER:
        return _("Conteneur de l’application");
    case KD_ROLE_STATE:
        return _("État des fenêtres");
    case KD_ROLE_SHORTCUT:
        return _("Raccourci vers l’application");
    case KD_ROLE_SERVICE:
        return _("Service Windows");
    case KD_ROLE_TASK:
        return _("Tâche planifiée");
    case KD_ROLE_REGISTRY:
        return _("Clé de registre");
    case KD_ROLE_UNINSTALL:
        return _("Entrée de la liste des programmes installés");
    case KD_ROLE_STARTUP:
        return _("Lancement automatique");
    case KD_ROLE_HELPER:
        return _("Outil d’aide avec droits administrateur");
    case KD_ROLE_RECEIPT:
        return _("Reçu d’installation");
    case KD_ROLE_DOCK:
        return _("Lien vers l’application");
    default:
        return _("Reste de l’application");
    }
}

static char *why_text(const kd_leftover *l, gboolean checked)
{
    const char *base = l->personal ? (checked ? _("Tes données, supprimées selon ton choix")
                                              : _("Tes données, gardées selon ton choix"))
                                   : role_text(l->role);
    if (l->confidence == KD_CONFIDENCE_UNCERTAIN) {
        return g_strdup_printf(_("%s · peut-être partagé avec un autre logiciel"), base);
    }
    return g_strdup(base);
}

/* ---------- Calculs ---------- */

static gboolean keep_personal(KondoReview *self, KondoItem *item)
{
    if (self->global_mode == 1) {
        return TRUE;
    }
    if (self->global_mode == 2) {
        return FALSE;
    }
    switch (kondo_item_get_personal_choice(item)) {
    case KONDO_PERSONAL_KEEP:
        return TRUE;
    case KONDO_PERSONAL_DELETE:
        return FALSE;
    default:
        /* Réglage de l'éditeur ; « Demander » garde tant que rien n'est choisi. */
        return kondo_item_get_publisher_data(item) != KONDO_DATA_DELETE;
    }
}

/* Applique le choix sur les données personnelles aux cases du logiciel. */
static void apply_personal(KondoReview *self, KondoItem *item)
{
    const kd_leftovers *l = kondo_item_get_leftovers(item);
    gboolean keep = keep_personal(self, item);
    for (size_t i = 0; l != NULL && i < l->count; i++) {
        if (l->items[i].personal) {
            kondo_item_set_checked(item, (guint)i, !keep);
        }
    }
}

/* Place libérée : restes sûrs, plus les restes cochés. Avant l'analyse, la
 * taille du logiciel sert d'estimation. */
static gint64 item_freed(KondoItem *item)
{
    const kd_leftovers *l = kondo_item_get_leftovers(item);
    if (kondo_item_get_analysis_state(item) != KONDO_ANALYSIS_DONE || l == NULL) {
        return MAX(kondo_item_get_size(item), 0);
    }
    gint64 total = 0;
    for (size_t i = 0; i < l->count; i++) {
        const kd_leftover *x = &l->items[i];
        if (x->size > 0 && (x->confidence == KD_CONFIDENCE_SAFE || kondo_item_get_checked(item, (guint)i))) {
            total += x->size;
        }
    }
    return total;
}

static gint64 item_kept(KondoItem *item)
{
    const kd_leftovers *l = kondo_item_get_leftovers(item);
    gint64 total = 0;
    for (size_t i = 0; l != NULL && i < l->count; i++) {
        const kd_leftover *x = &l->items[i];
        if (x->personal && x->size > 0 && !kondo_item_get_checked(item, (guint)i)) {
            total += x->size;
        }
    }
    return total;
}

/* ---------- Lignes ---------- */

typedef struct {
    Card *card;
    guint index;
} CheckRef;

static void check_ref_free(gpointer data, GClosure *closure)
{
    (void)closure;
    g_free(data);
}

static void on_item_check_toggled(GtkCheckButton *check, CheckRef *ref)
{
    KondoReview *self = ref->card->review;
    if (self->syncing) {
        return;
    }
    kondo_item_set_checked(ref->card->item, ref->index, gtk_check_button_get_active(check));
    /* La ligne change de texte (données gardées ou supprimées) : la carte se
     * reconstruit après le signal, et les totaux suivent. */
    ref->card->dirty = TRUE;
    schedule_rebuild(self);
}

static GtkWidget *leftover_row(Card *card, guint index, gboolean with_check, gboolean show_app, const char *css)
{
    const kd_leftover *l = &kondo_item_get_leftovers(card->item)->items[index];
    gboolean checked = kondo_item_get_checked(card->item, index);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(row, "rv-row");
    if (css != NULL) {
        gtk_widget_add_css_class(row, css);
    }

    if (with_check) {
        GtkWidget *check = gtk_check_button_new();
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), checked);
        gtk_widget_set_valign(check, GTK_ALIGN_CENTER);
        CheckRef *ref = g_new(CheckRef, 1);
        ref->card = card;
        ref->index = index;
        g_signal_connect_data(check, "toggled", G_CALLBACK(on_item_check_toggled), ref, check_ref_free, 0);
        gtk_box_append(GTK_BOX(row), check);
    }

    GtkWidget *what = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(what, TRUE);
    g_autofree char *where = display_location(l);
    GtkWidget *path = gtk_label_new(where);
    gtk_label_set_xalign(GTK_LABEL(path), 0);
    gtk_label_set_ellipsize(GTK_LABEL(path), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_tooltip_text(path, l->location);
    gtk_widget_add_css_class(path, "rv-path");
    g_autofree char *why = why_text(l, checked);
    GtkWidget *why_label = gtk_label_new(why);
    gtk_label_set_xalign(GTK_LABEL(why_label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(why_label), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(why_label, "rv-why");
    gtk_box_append(GTK_BOX(what), path);
    gtk_box_append(GTK_BOX(what), why_label);
    gtk_box_append(GTK_BOX(row), what);

    if (show_app) {
        GtkWidget *app = gtk_label_new(kondo_item_get_app(card->item)->name);
        gtk_widget_set_size_request(app, 140, -1);
        gtk_label_set_xalign(GTK_LABEL(app), 0);
        gtk_label_set_ellipsize(GTK_LABEL(app), PANGO_ELLIPSIZE_END);
        gtk_widget_add_css_class(app, "rv-app");
        gtk_box_append(GTK_BOX(row), app);
    }

    g_autofree char *size = format_size_or_dash(l->size);
    GtkWidget *size_label = gtk_label_new(size);
    gtk_widget_set_size_request(size_label, 72, -1);
    gtk_label_set_xalign(GTK_LABEL(size_label), 1);
    gtk_widget_add_css_class(size_label, "rv-num");
    gtk_box_append(GTK_BOX(row), size_label);
    return row;
}

static GtkWidget *chevron_button(gboolean open)
{
    GtkWidget *button = gtk_button_new_from_icon_name(open ? "kondo-chevron-down-symbolic" : "kondo-chevron-right-symbolic");
    gtk_widget_add_css_class(button, "flat");
    gtk_widget_add_css_class(button, "rv-chevron");
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    return button;
}

/* ---------- Cartes des logiciels ---------- */

static void on_probable_toggle_open(GtkButton *button, Card *card)
{
    (void)button;
    card->probable_open = !card->probable_open;
    card->dirty = TRUE;
    schedule_rebuild(card->review);
}

static void on_safe_toggle_open(GtkButton *button, Card *card)
{
    (void)button;
    card->safe_open = !card->safe_open;
    card->dirty = TRUE;
    schedule_rebuild(card->review);
}

static void on_group_check_toggled(GtkCheckButton *check, Card *card)
{
    if (card->review->syncing) {
        return;
    }
    gboolean on = gtk_check_button_get_active(check);
    const kd_leftovers *l = kondo_item_get_leftovers(card->item);
    for (size_t i = 0; l != NULL && i < l->count; i++) {
        if (l->items[i].confidence == KD_CONFIDENCE_PROBABLE) {
            kondo_item_set_checked(card->item, (guint)i, on);
        }
    }
    card->dirty = TRUE;
    schedule_rebuild(card->review);
}

static void on_remove_clicked(GtkButton *button, Card *card)
{
    (void)button;
    KondoReview *self = card->review;
    g_autoptr(KondoItem) item = g_object_ref(card->item);
    if (self->remove != NULL) {
        self->remove(item, self->data);
    }
}

static void on_personal_choice(GtkDropDown *dropdown, GParamSpec *pspec, Card *card)
{
    (void)pspec;
    if (card->review->syncing) {
        return;
    }
    kondo_item_set_personal_choice(card->item, (KondoPersonalChoice)gtk_drop_down_get_selected(dropdown));
    apply_personal(card->review, card->item);
    card->dirty = TRUE;
    schedule_rebuild(card->review);
}

static GtkWidget *card_icon(KondoItem *item, int size)
{
    GtkWidget *icon = gtk_overlay_new();
    gtk_widget_add_css_class(icon, "rv-icon");
    gtk_widget_set_size_request(icon, size, size);
    gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
    const char *name = kondo_item_get_app(item)->name;
    gunichar first = g_unichar_toupper(g_utf8_get_char_validated(name, -1));
    char initial[8] = {0};
    if (first != (gunichar)-1 && first != (gunichar)-2) {
        g_unichar_to_utf8(first, initial);
    }
    GtkWidget *letter = gtk_label_new(initial);
    gtk_widget_add_css_class(letter, "initial");
    gtk_overlay_set_child(GTK_OVERLAY(icon), letter);
    GdkPaintable *paintable = kondo_item_get_icon(item);
    if (paintable != NULL) {
        GtkWidget *picture = gtk_picture_new_for_paintable(paintable);
        gtk_picture_set_content_fit(GTK_PICTURE(picture), GTK_CONTENT_FIT_CONTAIN);
        gtk_picture_set_can_shrink(GTK_PICTURE(picture), TRUE);
        gtk_overlay_add_overlay(GTK_OVERLAY(icon), picture);
        gtk_widget_set_visible(letter, FALSE);
    }
    return icon;
}

static GtkWidget *card_head(Card *card)
{
    KondoItem *item = card->item;
    const kd_app *app = kondo_item_get_app(item);
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(head, "rv-app-head");
    gtk_box_append(GTK_BOX(head), card_icon(item, 36));

    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(names, TRUE);
    gtk_widget_set_valign(names, GTK_ALIGN_CENTER);
    GtkWidget *name = gtk_label_new(app->name);
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(name, "rv-app-name");
    gtk_box_append(GTK_BOX(names), name);
    GString *sub = g_string_new(app->publisher ? app->publisher : "");
    if (app->version != NULL) {
        g_string_append_printf(sub, sub->len ? _(" · version %s") : _("version %s"), app->version);
    }
    if (sub->len > 0) {
        GtkWidget *sub_label = gtk_label_new(sub->str);
        gtk_label_set_xalign(GTK_LABEL(sub_label), 0);
        gtk_label_set_ellipsize(GTK_LABEL(sub_label), PANGO_ELLIPSIZE_END);
        gtk_widget_add_css_class(sub_label, "rv-app-sub");
        gtk_box_append(GTK_BOX(names), sub_label);
    }
    g_string_free(sub, TRUE);
    gtk_box_append(GTK_BOX(head), names);

    /* Sélecteur « Données perso. », seulement si des données ont été trouvées (F4.2). */
    if (kondo_item_get_analysis_state(item) == KONDO_ANALYSIS_DONE && kondo_item_has_personal(item)) {
        GtkWidget *select = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_add_css_class(select, "rv-select");
        gtk_widget_set_valign(select, GTK_ALIGN_CENTER);
        GtkWidget *key = gtk_label_new(_("Données perso."));
        gtk_widget_add_css_class(key, "rv-select-key");
        gtk_box_append(GTK_BOX(select), key);
        /* « Par défaut » suit le réglage de l'éditeur dans les paramètres ;
         * « Demander » s'affiche « À choisir » (F4.2). */
        int publisher = kondo_item_get_publisher_data(item);
        gboolean ask = publisher == KONDO_DATA_ASK;
        const char *choices[] = {ask ? _("À choisir") : _("Par défaut"), _("Garder"), _("Supprimer"), NULL};
        GtkWidget *dropdown = gtk_drop_down_new_from_strings(choices);
        if (ask && kondo_item_get_personal_choice(item) == KONDO_PERSONAL_DEFAULT) {
            gtk_widget_add_css_class(select, "rv-ask");
        }
        card->review->syncing = TRUE;
        gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), (guint)kondo_item_get_personal_choice(item));
        card->review->syncing = FALSE;
        gtk_widget_set_sensitive(dropdown, card->review->global_mode == 0);
        const char *tip = _("Réglé pour tout le lot en haut à droite");
        if (card->review->global_mode == 0) {
            tip = ask ? _("Tu as demandé à choisir pour cet éditeur : tes données restent gardées tant que tu "
                          "ne choisis pas")
                      : publisher == KONDO_DATA_DELETE ? _("Par défaut pour cet éditeur : tes données sont supprimées")
                                                       : _("Par défaut : tes données sont gardées");
        }
        gtk_widget_set_tooltip_text(dropdown, tip);
        g_signal_connect(dropdown, "notify::selected", G_CALLBACK(on_personal_choice), card);
        gtk_box_append(GTK_BOX(select), dropdown);
        gtk_box_append(GTK_BOX(head), select);
    }

    g_autofree char *size = kondo_format_size(item_freed(item));
    card->size_label = gtk_label_new(size);
    gtk_widget_set_size_request(card->size_label, 72, -1);
    gtk_label_set_xalign(GTK_LABEL(card->size_label), 1);
    gtk_widget_add_css_class(card->size_label, "rv-app-size");
    gtk_box_append(GTK_BOX(head), card->size_label);

    GtkWidget *remove = gtk_button_new_with_label(_("Retirer"));
    gtk_widget_add_css_class(remove, "rv-button");
    gtk_widget_set_valign(remove, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(remove, _("Retirer ce logiciel de la corbeille"));
    g_signal_connect(remove, "clicked", G_CALLBACK(on_remove_clicked), card);
    gtk_box_append(GTK_BOX(head), remove);
    return head;
}

static void card_body(Card *card, GtkWidget *box)
{
    KondoItem *item = card->item;
    KondoAnalysisState state = kondo_item_get_analysis_state(item);
    if (state == KONDO_ANALYSIS_NONE || state == KONDO_ANALYSIS_RUNNING) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_widget_add_css_class(row, "rv-row");
        GtkWidget *spinner = gtk_spinner_new();
        gtk_spinner_start(GTK_SPINNER(spinner));
        gtk_box_append(GTK_BOX(row), spinner);
        GtkWidget *label = gtk_label_new(_("Kondo cherche les restes de ce logiciel…"));
        gtk_widget_add_css_class(label, "rv-why");
        gtk_box_append(GTK_BOX(row), label);
        gtk_box_append(GTK_BOX(box), row);
        return;
    }
    if (state == KONDO_ANALYSIS_FAILED) {
        g_autofree char *text = g_strdup_printf(_("Analyse impossible : %s"), kondo_item_get_analysis_error(item));
        GtkWidget *row = gtk_label_new(text);
        gtk_label_set_xalign(GTK_LABEL(row), 0);
        gtk_label_set_wrap(GTK_LABEL(row), TRUE);
        gtk_widget_add_css_class(row, "rv-row");
        gtk_widget_add_css_class(row, "rv-why");
        gtk_box_append(GTK_BOX(box), row);
        return;
    }

    const kd_leftovers *l = kondo_item_get_leftovers(item);
    guint probable = 0, probable_on = 0;
    gboolean kept_personal = FALSE;
    gint64 probable_size = 0, safe_size = 0, safe_files = 0;
    for (size_t i = 0; i < l->count; i++) {
        const kd_leftover *x = &l->items[i];
        gboolean on = kondo_item_get_checked(item, (guint)i);
        if (x->confidence == KD_CONFIDENCE_PROBABLE) {
            probable++;
            probable_on += on ? 1 : 0;
            probable_size += on && x->size > 0 ? x->size : 0;
            kept_personal |= x->personal && !on;
        } else if (x->confidence == KD_CONFIDENCE_SAFE) {
            safe_size += x->size > 0 ? x->size : 0;
            safe_files += x->files;
        }
    }

    /* Groupe « Probables » : cochés par défaut, décochables (F3.2). */
    if (probable > 0) {
        GtkWidget *group = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_widget_add_css_class(group, "rv-group");
        GtkWidget *chevron = chevron_button(card->probable_open);
        g_signal_connect(chevron, "clicked", G_CALLBACK(on_probable_toggle_open), card);
        gtk_box_append(GTK_BOX(group), chevron);
        GtkWidget *check = gtk_check_button_new();
        card->review->syncing = TRUE;
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), probable_on == probable);
        gtk_check_button_set_inconsistent(GTK_CHECK_BUTTON(check), probable_on > 0 && probable_on < probable);
        card->review->syncing = FALSE;
        gtk_widget_set_valign(check, GTK_ALIGN_CENTER);
        g_signal_connect(check, "toggled", G_CALLBACK(on_group_check_toggled), card);
        gtk_box_append(GTK_BOX(group), check);
        g_autofree char *detail = g_strdup_printf(_("%u sur %u cochés"), probable_on, probable);
        g_autofree char *markup = g_markup_printf_escaped(
            "<span weight=\"500\">%s</span> <span foreground=\"#737373\">· %s%s</span>", _("Probables"), detail,
            kept_personal ? _(" · tes données gardées") : "");
        GtkWidget *label = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(label), markup);
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_widget_set_hexpand(label, TRUE);
        gtk_box_append(GTK_BOX(group), label);
        g_autofree char *size = kondo_format_size(probable_size);
        GtkWidget *size_label = gtk_label_new(size);
        gtk_widget_set_size_request(size_label, 72, -1);
        gtk_label_set_xalign(GTK_LABEL(size_label), 1);
        gtk_widget_add_css_class(size_label, "rv-num");
        gtk_box_append(GTK_BOX(group), size_label);
        gtk_box_append(GTK_BOX(box), group);

        if (card->probable_open) {
            for (size_t i = 0; i < l->count; i++) {
                if (l->items[i].confidence == KD_CONFIDENCE_PROBABLE) {
                    gtk_box_append(GTK_BOX(box), leftover_row(card, (guint)i, TRUE, FALSE, "item"));
                }
            }
        }
    }

    /* Ligne « Sûrs » : supprimés automatiquement, non listés par défaut. */
    if (safe_files > 0) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_widget_add_css_class(row, "rv-row");
        gtk_widget_add_css_class(row, "safe");
        GtkWidget *chevron = chevron_button(card->safe_open);
        g_signal_connect(chevron, "clicked", G_CALLBACK(on_safe_toggle_open), card);
        gtk_box_append(GTK_BOX(row), chevron);
        g_autofree char *count = kondo_format_count(safe_files);
        g_autofree char *text = g_strdup_printf(
            g_dngettext(NULL, "Sûrs · %s élément supprimé automatiquement", "Sûrs · %s éléments supprimés automatiquement",
                        (gulong)safe_files),
            count);
        GtkWidget *label = gtk_label_new(text);
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_widget_add_css_class(label, "rv-safe-text");
        gtk_box_append(GTK_BOX(row), label);
        GtkWidget *link = gtk_button_new_with_label(card->safe_open ? _("Masquer le détail") : _("Voir le détail"));
        gtk_widget_add_css_class(link, "flat");
        gtk_widget_add_css_class(link, "rv-link");
        g_signal_connect(link, "clicked", G_CALLBACK(on_safe_toggle_open), card);
        gtk_box_append(GTK_BOX(row), link);
        GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_hexpand(spacer, TRUE);
        gtk_box_append(GTK_BOX(row), spacer);
        g_autofree char *size = kondo_format_size(safe_size);
        GtkWidget *size_label = gtk_label_new(size);
        gtk_widget_set_size_request(size_label, 72, -1);
        gtk_label_set_xalign(GTK_LABEL(size_label), 1);
        gtk_widget_add_css_class(size_label, "rv-num");
        gtk_box_append(GTK_BOX(row), size_label);
        gtk_box_append(GTK_BOX(box), row);

        if (card->safe_open) {
            guint shown = 0, total = 0;
            for (size_t i = 0; i < l->count; i++) {
                if (l->items[i].confidence != KD_CONFIDENCE_SAFE) {
                    continue;
                }
                total++;
                if (shown < SAFE_DETAIL_MAX) {
                    gtk_box_append(GTK_BOX(box), leftover_row(card, (guint)i, FALSE, FALSE, "item"));
                    shown++;
                }
            }
            if (total > shown) {
                g_autofree char *more = g_strdup_printf(_("… et %u autres, inscrits au journal"), total - shown);
                GtkWidget *more_label = gtk_label_new(more);
                gtk_label_set_xalign(GTK_LABEL(more_label), 0);
                gtk_widget_add_css_class(more_label, "rv-row");
                gtk_widget_add_css_class(more_label, "rv-why");
                gtk_box_append(GTK_BOX(box), more_label);
            }
        }
    }

    if (probable == 0 && safe_files == 0) {
        GtkWidget *none = gtk_label_new(_("Aucun reste trouvé en dehors de l’application."));
        gtk_label_set_xalign(GTK_LABEL(none), 0);
        gtk_widget_add_css_class(none, "rv-row");
        gtk_widget_add_css_class(none, "rv-why");
        gtk_box_append(GTK_BOX(box), none);
    }
}

static void card_rebuild(Card *card)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(card->frame)) != NULL) {
        gtk_box_remove(GTK_BOX(card->frame), child);
    }
    gtk_box_append(GTK_BOX(card->frame), card_head(card));
    card_body(card, card->frame);
    card->dirty = FALSE;
}

static void on_card_analysis(KondoItem *item, GParamSpec *pspec, Card *card)
{
    (void)item;
    (void)pspec;
    if (kondo_item_get_analysis_state(card->item) == KONDO_ANALYSIS_DONE) {
        apply_personal(card->review, card->item);
        /* Groupe ouvert d'emblée s'il contient des données gardées. */
        card->probable_open = kondo_item_has_personal(card->item);
    }
    card->dirty = TRUE;
    schedule_rebuild(card->review);
}

static void on_card_icon(KondoItem *item, GParamSpec *pspec, Card *card)
{
    (void)item;
    (void)pspec;
    card->dirty = TRUE;
    schedule_rebuild(card->review);
}

static Card *card_new(KondoReview *self, KondoItem *item)
{
    Card *card = g_new0(Card, 1);
    card->review = self;
    card->item = g_object_ref(item);
    card->frame = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(card->frame, "rv-card");
    card->analysis_handler = g_signal_connect(item, "notify::analysis", G_CALLBACK(on_card_analysis), card);
    card->icon_handler = g_signal_connect(item, "notify::icon", G_CALLBACK(on_card_icon), card);
    if (kondo_item_get_analysis_state(item) == KONDO_ANALYSIS_DONE) {
        apply_personal(self, item);
        card->probable_open = kondo_item_has_personal(item);
    }
    card_rebuild(card);
    return card;
}

static void card_free(gpointer data)
{
    Card *card = data;
    g_signal_handler_disconnect(card->item, card->analysis_handler);
    g_signal_handler_disconnect(card->item, card->icon_handler);
    if (gtk_widget_get_parent(card->frame) != NULL) {
        gtk_box_remove(GTK_BOX(gtk_widget_get_parent(card->frame)), card->frame);
    }
    g_object_unref(card->item);
    g_free(card);
}

/* ---------- Carte « éléments à vérifier » (incertains, F3.2) ---------- */

static Card *card_for(KondoReview *self, KondoItem *item)
{
    for (guint i = 0; i < self->cards->len; i++) {
        Card *card = self->cards->pdata[i];
        if (card->item == item) {
            return card;
        }
    }
    return NULL;
}

static guint count_uncertain(KondoReview *self)
{
    guint n = 0;
    for (guint i = 0; i < self->items->len; i++) {
        const kd_leftovers *l = kondo_item_get_leftovers(self->items->pdata[i]);
        for (size_t j = 0; l != NULL && j < l->count; j++) {
            n += l->items[j].confidence == KD_CONFIDENCE_UNCERTAIN ? 1 : 0;
        }
    }
    return n;
}

static void on_check_all_uncertain(GtkButton *button, KondoReview *self)
{
    (void)button;
    for (guint i = 0; i < self->items->len; i++) {
        KondoItem *item = self->items->pdata[i];
        const kd_leftovers *l = kondo_item_get_leftovers(item);
        for (size_t j = 0; l != NULL && j < l->count; j++) {
            if (l->items[j].confidence == KD_CONFIDENCE_UNCERTAIN) {
                kondo_item_set_checked(item, (guint)j, TRUE);
            }
        }
        Card *card = card_for(self, item);
        if (card != NULL) {
            card->dirty = TRUE;
        }
    }
    schedule_rebuild(self);
}

static void rebuild_uncertain(KondoReview *self)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(self->uncertain_slot)) != NULL) {
        gtk_box_remove(GTK_BOX(self->uncertain_slot), child);
    }
    guint n = count_uncertain(self);
    if (n == 0) {
        gtk_widget_set_visible(self->uncertain_slot, FALSE);
        return;
    }
    gtk_widget_set_visible(self->uncertain_slot, TRUE);

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(card, "rv-card");
    gtk_widget_add_css_class(card, "rv-to-review");
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(head, "rv-review-head");
    GtkWidget *icon = gtk_image_new_from_icon_name("kondo-triangle-alert-symbolic");
    gtk_widget_add_css_class(icon, "rv-alert");
    gtk_box_append(GTK_BOX(head), icon);
    GtkWidget *txt = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(txt, TRUE);
    g_autofree char *title = g_strdup_printf(
        g_dngettext(NULL, "%u élément à vérifier", "%u éléments à vérifier", n), n);
    GtkWidget *h2 = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(h2), 0);
    gtk_widget_add_css_class(h2, "rv-h2");
    GtkWidget *p = gtk_label_new(_("Kondo n’est pas sûr qu’ils n’appartiennent qu’à ces logiciels. Laissés décochés, ils "
                                   "seront conservés."));
    gtk_label_set_xalign(GTK_LABEL(p), 0);
    gtk_label_set_wrap(GTK_LABEL(p), TRUE);
    gtk_widget_add_css_class(p, "rv-muted");
    gtk_box_append(GTK_BOX(txt), h2);
    gtk_box_append(GTK_BOX(txt), p);
    gtk_box_append(GTK_BOX(head), txt);
    GtkWidget *all = gtk_button_new_with_label(_("Tout cocher"));
    gtk_widget_add_css_class(all, "rv-button");
    gtk_widget_set_valign(all, GTK_ALIGN_CENTER);
    g_signal_connect(all, "clicked", G_CALLBACK(on_check_all_uncertain), self);
    gtk_box_append(GTK_BOX(head), all);
    gtk_box_append(GTK_BOX(card), head);

    for (guint i = 0; i < self->items->len; i++) {
        KondoItem *item = self->items->pdata[i];
        Card *owner = card_for(self, item);
        const kd_leftovers *l = kondo_item_get_leftovers(item);
        for (size_t j = 0; owner != NULL && l != NULL && j < l->count; j++) {
            if (l->items[j].confidence == KD_CONFIDENCE_UNCERTAIN) {
                gtk_box_append(GTK_BOX(card), leftover_row(owner, (guint)j, TRUE, TRUE, NULL));
            }
        }
    }
    gtk_box_append(GTK_BOX(self->uncertain_slot), card);
}

/* ---------- Totaux, titre et barre du bas ---------- */

static void update_totals(KondoReview *self)
{
    gint64 freed = 0, kept = 0;
    GString *kept_names = g_string_new(NULL);
    for (guint i = 0; i < self->items->len; i++) {
        KondoItem *item = self->items->pdata[i];
        freed += item_freed(item);
        gint64 k = item_kept(item);
        if (k > 0) {
            kept += k;
            g_string_append_printf(kept_names, "%s%s", kept_names->len ? ", " : "", kondo_item_get_app(item)->name);
        }
    }
    guint n = self->items->len;
    g_autofree char *size = kondo_format_size(freed);
    g_autofree char *count = g_strdup_printf(g_dngettext(NULL, "%u logiciel", "%u logiciels", n), n);
    g_autofree char *title = g_markup_printf_escaped(
        "%s <span weight=\"400\" foreground=\"#737373\">· %s · %s</span>", _("Corbeille"), count, size);
    gtk_label_set_markup(GTK_LABEL(self->title_label), title);

    g_autofree char *total = NULL;
    if (kept > 0) {
        g_autofree char *kept_size = kondo_format_size(kept);
        total = g_strdup_printf(_("Libère ≈ %s · %s gardés (données personnelles de %s)"), size, kept_size,
                                kept_names->str);
    } else {
        total = g_strdup_printf(_("Libère ≈ %s"), size);
    }
    gtk_label_set_label(GTK_LABEL(self->total_label), total);
    g_string_free(kept_names, TRUE);

    guint uncertain = count_uncertain(self);
    gtk_widget_set_visible(self->pending_box, uncertain > 0);
    g_autofree char *pending = g_strdup_printf(
        g_dngettext(NULL, "%u élément à vérifier", "%u éléments à vérifier", uncertain), uncertain);
    gtk_label_set_label(GTK_LABEL(self->pending_label), pending);

    g_autofree char *action = g_strdup_printf(
        g_dngettext(NULL, "Désinstaller %u logiciel · %s", "Désinstaller %u logiciels · %s", n), n, size);
    gtk_label_set_label(GTK_LABEL(self->uninstall_label), action);

    /* Simulation et suppression attendent la fin de toutes les analyses. */
    gboolean ready = kondo_review_is_ready(self);
    gtk_widget_set_sensitive(self->simulate_button, ready);
    gtk_widget_set_sensitive(self->uninstall_button, ready);
    const char *wait = ready ? NULL : _("Kondo termine l’analyse des restes…");
    gtk_widget_set_tooltip_text(self->simulate_button, wait);
    gtk_widget_set_tooltip_text(self->uninstall_button, wait);
}

static gboolean rebuild_cb(gpointer data)
{
    KondoReview *self = data;
    self->rebuild_source = 0;
    for (guint i = 0; i < self->cards->len; i++) {
        Card *card = self->cards->pdata[i];
        if (card->dirty) {
            card_rebuild(card);
        }
    }
    rebuild_uncertain(self);
    update_totals(self);
    return G_SOURCE_REMOVE;
}

/* Les reconstructions passent par une idle : un widget ne se détruit jamais
 * pendant son propre signal. */
static void schedule_rebuild(KondoReview *self)
{
    if (self->rebuild_source == 0) {
        self->rebuild_source = g_idle_add(rebuild_cb, self);
    }
}

/* ---------- Barre de titre ---------- */

static void on_back(GtkButton *button, KondoReview *self)
{
    (void)button;
    if (self->back != NULL) {
        self->back(self->data);
    }
}

static void on_mode_toggled(GtkToggleButton *button, KondoReview *self)
{
    if (!gtk_toggle_button_get_active(button)) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        if (GTK_WIDGET(button) == self->modes[i]) {
            self->global_mode = i;
        }
    }
    for (guint i = 0; i < self->items->len; i++) {
        apply_personal(self, self->items->pdata[i]);
    }
    for (guint i = 0; i < self->cards->len; i++) {
        ((Card *)self->cards->pdata[i])->dirty = TRUE;
    }
    schedule_rebuild(self);
}

static void on_view_pending(GtkButton *button, KondoReview *self)
{
    (void)button;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self->scroller));
    gtk_adjustment_set_value(adj, 0);
}

static void build_header(KondoReview *self)
{
    self->header_start = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *back = gtk_button_new();
    GtkWidget *back_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_append(GTK_BOX(back_box), gtk_image_new_from_icon_name("kondo-arrow-left-symbolic"));
    gtk_box_append(GTK_BOX(back_box), gtk_label_new(_("Retour")));
    gtk_button_set_child(GTK_BUTTON(back), back_box);
    gtk_widget_add_css_class(back, "flat");
    gtk_widget_add_css_class(back, "rv-back");
    gtk_widget_set_tooltip_text(back, _("Revenir à la liste (Échap)"));
    g_signal_connect(back, "clicked", G_CALLBACK(on_back), self);
    gtk_box_append(GTK_BOX(self->header_start), back);
    self->title_label = gtk_label_new(NULL);
    gtk_widget_add_css_class(self->title_label, "rv-title");
    gtk_box_append(GTK_BOX(self->header_start), self->title_label);

    /* Données personnelles pour tout le lot (F4.2). */
    self->header_end = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *labels = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_valign(labels, GTK_ALIGN_CENTER);
    GtkWidget *title = gtk_label_new(_("Données personnelles"));
    gtk_label_set_xalign(GTK_LABEL(title), 1);
    gtk_widget_add_css_class(title, "rv-data-title");
    GtkWidget *sub = gtk_label_new(_("Par défaut, modifiable par logiciel"));
    gtk_label_set_xalign(GTK_LABEL(sub), 1);
    gtk_widget_add_css_class(sub, "rv-data-sub");
    gtk_box_append(GTK_BOX(labels), title);
    gtk_box_append(GTK_BOX(labels), sub);
    gtk_box_append(GTK_BOX(self->header_end), labels);

    GtkWidget *seg = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(seg, "rv-seg");
    gtk_widget_set_valign(seg, GTK_ALIGN_CENTER);
    const char *labels_text[] = {_("Selon l’éditeur"), _("Tout garder"), _("Tout supprimer")};
    for (int i = 0; i < 3; i++) {
        self->modes[i] = gtk_toggle_button_new_with_label(labels_text[i]);
        if (i > 0) {
            gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(self->modes[i]), GTK_TOGGLE_BUTTON(self->modes[0]));
        }
        g_signal_connect(self->modes[i], "toggled", G_CALLBACK(on_mode_toggled), self);
        gtk_box_append(GTK_BOX(seg), self->modes[i]);
    }
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(self->modes[0]), TRUE);
    gtk_box_append(GTK_BOX(self->header_end), seg);
}

/* ---------- Construction ---------- */

static void on_simulate_clicked(GtkButton *button, KondoReview *self)
{
    (void)button;
    if (self->simulate != NULL) {
        self->simulate(self->data);
    }
}

static void on_uninstall_clicked(GtkButton *button, KondoReview *self)
{
    (void)button;
    if (self->uninstall != NULL) {
        self->uninstall(self->data);
    }
}

KondoReview *kondo_review_new(KondoReviewRemoveFn remove, KondoReviewBackFn back, KondoReviewBackFn simulate,
                              KondoReviewBackFn uninstall, gpointer data)
{
    KondoReview *self = g_new0(KondoReview, 1);
    self->remove = remove;
    self->back = back;
    self->simulate = simulate;
    self->uninstall = uninstall;
    self->data = data;
    self->items = g_ptr_array_new_with_free_func(g_object_unref);
    self->cards = g_ptr_array_new_with_free_func(card_free);

    self->content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(self->content, "review");

    self->scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(self->scroller, TRUE);
    GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_add_css_class(inner, "rv-inner");
    gtk_widget_set_size_request(inner, 1040, -1);
    gtk_widget_set_halign(inner, GTK_ALIGN_CENTER);
    self->uncertain_slot = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    self->cards_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_box_append(GTK_BOX(inner), self->uncertain_slot);
    gtk_box_append(GTK_BOX(inner), self->cards_box);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(self->scroller), inner);
    gtk_box_append(GTK_BOX(self->content), self->scroller);

    /* Barre du bas. */
    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(footer, "rv-footer");
    self->pending_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(self->pending_box, "rv-pending");
    gtk_widget_set_valign(self->pending_box, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(self->pending_box), gtk_image_new_from_icon_name("kondo-triangle-alert-symbolic"));
    self->pending_label = gtk_label_new(NULL);
    gtk_box_append(GTK_BOX(self->pending_box), self->pending_label);
    GtkWidget *view = gtk_button_new_with_label(_("Voir"));
    gtk_widget_add_css_class(view, "flat");
    gtk_widget_add_css_class(view, "rv-link");
    g_signal_connect(view, "clicked", G_CALLBACK(on_view_pending), self);
    gtk_box_append(GTK_BOX(self->pending_box), view);
    gtk_box_append(GTK_BOX(footer), self->pending_box);
    self->total_label = gtk_label_new(NULL);
    gtk_label_set_ellipsize(GTK_LABEL(self->total_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(self->total_label), 0);
    gtk_widget_set_hexpand(self->total_label, TRUE);
    gtk_widget_add_css_class(self->total_label, "rv-total");
    gtk_widget_set_valign(self->total_label, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(footer), self->total_label);

    GtkWidget *simulate_btn = gtk_button_new();
    GtkWidget *sim_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(sim_box), gtk_image_new_from_icon_name("kondo-flask-conical-symbolic"));
    gtk_box_append(GTK_BOX(sim_box), gtk_label_new(_("Simuler sans rien supprimer")));
    gtk_button_set_child(GTK_BUTTON(simulate_btn), sim_box);
    gtk_widget_add_css_class(simulate_btn, "rv-button");
    gtk_widget_set_valign(simulate_btn, GTK_ALIGN_CENTER);
    g_signal_connect(simulate_btn, "clicked", G_CALLBACK(on_simulate_clicked), self);
    self->simulate_button = simulate_btn;
    gtk_box_append(GTK_BOX(footer), simulate_btn);

    GtkWidget *uninstall_btn = gtk_button_new();
    self->uninstall_label = gtk_label_new(NULL);
    gtk_button_set_child(GTK_BUTTON(uninstall_btn), self->uninstall_label);
    gtk_widget_add_css_class(uninstall_btn, "primary");
    gtk_widget_set_valign(uninstall_btn, GTK_ALIGN_CENTER);
    g_signal_connect(uninstall_btn, "clicked", G_CALLBACK(on_uninstall_clicked), self);
    self->uninstall_button = uninstall_btn;
    gtk_box_append(GTK_BOX(footer), uninstall_btn);
    gtk_box_append(GTK_BOX(self->content), footer);

    build_header(self);
    g_object_ref_sink(self->content);
    g_object_ref_sink(self->header_start);
    g_object_ref_sink(self->header_end);
    return self;
}

void kondo_review_free(KondoReview *self)
{
    if (self == NULL) {
        return;
    }
    g_clear_handle_id(&self->rebuild_source, g_source_remove);
    g_ptr_array_unref(self->cards);
    g_ptr_array_unref(self->items);
    g_object_unref(self->content);
    g_object_unref(self->header_start);
    g_object_unref(self->header_end);
    g_free(self);
}

GtkWidget *kondo_review_get_content(KondoReview *self)
{
    return self->content;
}

GtkWidget *kondo_review_get_header_start(KondoReview *self)
{
    return self->header_start;
}

GtkWidget *kondo_review_get_header_end(KondoReview *self)
{
    return self->header_end;
}

void kondo_review_set_items(KondoReview *self, GPtrArray *items)
{
    g_ptr_array_set_size(self->cards, 0);
    g_ptr_array_set_size(self->items, 0);
    for (guint i = 0; i < items->len; i++) {
        KondoItem *item = items->pdata[i];
        g_ptr_array_add(self->items, g_object_ref(item));
        Card *card = card_new(self, item);
        g_ptr_array_add(self->cards, card);
        gtk_box_append(GTK_BOX(self->cards_box), card->frame);
    }
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self->scroller));
    gtk_adjustment_set_value(adj, 0);
    rebuild_uncertain(self);
    update_totals(self);
}

void kondo_review_remove_item(KondoReview *self, KondoItem *item)
{
    for (guint i = 0; i < self->cards->len; i++) {
        if (((Card *)self->cards->pdata[i])->item == item) {
            g_ptr_array_remove_index(self->cards, i);
            break;
        }
    }
    g_ptr_array_remove(self->items, item);
    rebuild_uncertain(self);
    update_totals(self);
}

guint kondo_review_get_n_items(KondoReview *self)
{
    return self->items->len;
}

GPtrArray *kondo_review_get_items(KondoReview *self)
{
    return self->items;
}

gboolean kondo_review_is_ready(KondoReview *self)
{
    if (self->items->len == 0) {
        return FALSE;
    }
    for (guint i = 0; i < self->items->len; i++) {
        KondoAnalysisState st = kondo_item_get_analysis_state(self->items->pdata[i]);
        if (st == KONDO_ANALYSIS_NONE || st == KONDO_ANALYSIS_RUNNING) {
            return FALSE;
        }
    }
    return TRUE;
}
