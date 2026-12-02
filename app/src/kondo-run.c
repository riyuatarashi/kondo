// SPDX-License-Identifier: GPL-3.0-only
// Exécution d'un lot (F4, F5, F7.1, ADR-030) : confirmation fusionnée avec
// les droits (maquette 03), progression (maquette 04), ticket de caisse
// (maquette 05). Le lot tourne dans un thread ; l'interface suit par des
// événements.
#include "kondo-run.h"

#include <glib/gi18n.h>

#include "format.h"
#include "prefs.h"

typedef enum {
    APP_WAITING,
    APP_RUNNING,
    APP_DONE,
    APP_ERROR,
    APP_SKIPPED,
} AppState;

typedef struct {
    KondoItem *item;
    size_t index;   /* dans l'inventaire */
    char *name;
    gint64 planned; /* octets attendus */
    gint64 freed;
    gint64 kept;    /* données personnelles gardées */
    AppState state;
    guint errors;
    char *last_error;
    GtkWidget *state_label;
    GtkWidget *size_label;
    GtkWidget *detail_label;
    GtkWidget *bar;
    GtkWidget *icon;
} RunApp;

struct _KondoRun {
    KondoRunFn started;
    KondoRunFn finished;
    gpointer data;
    GtkOverlay *overlay;
    GtkWidget *background;
    GtkWidget *modal; /* fenêtre modale affichée, ou NULL */

    /* Écran de progression (maquette 04). */
    GtkWidget *content;
    GtkWidget *title;
    GtkWidget *subtitle;
    GtkWidget *percent;
    GtkWidget *count;
    GtkWidget *freed_label;
    GtkWidget *bar;
    GtkWidget *stop_button;
    GtkWidget *stop_label;
    GtkWidget *stop_note;
    GtkWidget *end_dropdown;
    GtkWidget *apps_box;
    GtkWidget *live_list;
    GtkWidget *live_revealer;
    GtkWidget *live_chevron;
    GtkWidget *live_count;

    /* Lot. */
    kd_plan *plan;
    GPtrArray *items; /* KondoItem* possédés */
    GPtrArray *apps;  /* RunApp* possédés */
    gboolean *skip;   /* opérations écartées (droits indisponibles) */
    GPtrArray *mismatch_checks;
    GtkWidget *confirm_button;
    gboolean busy;
    gint64 planned;
    gint64 freed;
    guint actions;
    gint64 started_at;
    gint64 ended_at;
    char *batch_dir;
    int64_t batch_id;
    guint backups;
    char *abort_message;
    gboolean cancelled;

    /* Partagé avec le thread. */
    volatile int stop_after;  /* « Arrêter après ce logiciel » */
    volatile int end_action;  /* kd_end_action, modifiable pendant le lot */
    GMutex lock;
    GCond cond;
    int answer;               /* réponse à « app toujours ouverte » */
    gint64 thread_freed;      /* octets supprimés, comptés par le thread (sous lock) */
    guint approval_timer;
};

static void show_progress(KondoRun *self);
static void show_ticket(KondoRun *self);
static void start_batch(KondoRun *self);

/* ---------- Outils ---------- */

static gboolean on_mac(void)
{
#ifdef __APPLE__
    return TRUE;
#else
    return FALSE;
#endif
}

static GtkWidget *label(const char *text, const char *css, float xalign)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    if (css != NULL) {
        gtk_widget_add_css_class(l, css);
    }
    return l;
}

static GtkWidget *markup_label(const char *markup, const char *css)
{
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), markup);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 70); /* la modale fait 760 px */
    if (css != NULL) {
        gtk_widget_add_css_class(l, css);
    }
    return l;
}

static GtkWidget *hspacer(void)
{
    GtkWidget *s = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(s, TRUE);
    return s;
}

static RunApp *app_for(KondoRun *self, size_t index)
{
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        if (a->index == index) {
            return a;
        }
    }
    return NULL;
}

/* Les désinstalleurs non vérifiés passent par une demande de droits séparée,
 * lancée par Kondo lui-même (F5.4) ; le reste des opérations administrateur
 * passe par le processus administrateur du lot. */
static gboolean admin_route(const kd_op *op)
{
    return op->needs_admin && !(op->kind == KD_OP_RUN_UNINSTALLER && op->trust != KD_TRUST_SIGNED);
}

static void run_app_free(gpointer data)
{
    RunApp *a = data;
    g_clear_object(&a->item);
    g_free(a->name);
    g_free(a->last_error);
    g_free(a);
}

/* ---------- Fenêtres modales (sur fond assombri) ---------- */

static void close_modal(KondoRun *self)
{
    if (self->modal != NULL) {
        gtk_overlay_remove_overlay(self->overlay, self->modal);
        self->modal = NULL;
    }
    gtk_widget_set_sensitive(self->background, TRUE);
}

static GtkWidget *open_modal(KondoRun *self, GtkWidget *card)
{
    close_modal(self);
    GtkWidget *scrim = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(scrim, "scrim");
    gtk_widget_set_halign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_vexpand(card, TRUE);
    gtk_box_append(GTK_BOX(scrim), card);
    gtk_overlay_add_overlay(self->overlay, scrim);
    gtk_widget_set_sensitive(self->background, FALSE);
    self->modal = scrim;
    return scrim;
}

/* ---------- Confirmation et droits (maquette 03, F4.3, F5.2) ---------- */

typedef struct {
    guint uninstallers, paths, regkeys, services, tasks, launchd, docks, receipts, admin;
    gint64 files, size;
    GString *service_names;
    GString *task_names;
} PlanCounts;

static PlanCounts count_plan(KondoRun *self)
{
    PlanCounts c = {0};
    c.service_names = g_string_new(NULL);
    c.task_names = g_string_new(NULL);
    for (size_t i = 0; i < self->plan->count; i++) {
        const kd_op *op = &self->plan->ops[i];
        if (self->skip[i]) {
            continue;
        }
        c.admin += admin_route(op) ? 1 : 0;
        c.size += op->size > 0 ? op->size : 0;
        switch (op->kind) {
        case KD_OP_RUN_UNINSTALLER:
            c.uninstallers++;
            break;
        case KD_OP_DELETE_PATH:
            c.paths++;
            c.files += op->files > 0 ? op->files : 1;
            break;
        case KD_OP_DELETE_REGKEY:
            c.regkeys++;
            break;
        case KD_OP_DELETE_SERVICE:
            c.services++;
            g_string_append_printf(c.service_names, "%s%s", c.service_names->len ? " · " : "", op->target);
            break;
        case KD_OP_DELETE_TASK:
            c.tasks++;
            g_string_append_printf(c.task_names, "%s%s", c.task_names->len ? " · " : "", op->target);
            break;
        case KD_OP_DELETE_LAUNCHD:
            c.launchd++;
            break;
        case KD_OP_REMOVE_DOCK:
            c.docks++;
            break;
        case KD_OP_FORGET_RECEIPT:
            c.receipts++;
            break;
        default:
            break;
        }
    }
    return c;
}

/* Une ligne du résumé : texte (balisage) à gauche, précision à droite, et un
 * détail dépliable facultatif. */
static GtkWidget *summary_line(const char *markup, const char *right, const char *right_css, GtkWidget *detail)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(box, "cf-line");
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *text = markup_label(markup, NULL);
    gtk_widget_set_hexpand(text, TRUE);
    gtk_box_append(GTK_BOX(head), text);
    if (right != NULL) {
        GtkWidget *r = label(right, "cf-right", 1);
        gtk_label_set_ellipsize(GTK_LABEL(r), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(r), 40);
        if (right_css != NULL) {
            gtk_widget_add_css_class(r, right_css);
        }
        gtk_box_append(GTK_BOX(head), r);
    }
    if (detail != NULL) {
        /* Ligne dépliable : l'expander porte sa propre flèche. */
        GtkWidget *expander = gtk_expander_new(NULL);
        gtk_expander_set_label_widget(GTK_EXPANDER(expander), head);
        gtk_expander_set_child(GTK_EXPANDER(expander), detail);
        gtk_widget_add_css_class(expander, "cf-expander");
        gtk_box_append(GTK_BOX(box), expander);
    } else {
        gtk_box_append(GTK_BOX(box), head);
    }
    return box;
}

static void update_confirm_button(KondoRun *self)
{
    gboolean ok = TRUE;
    for (guint i = 0; i < self->mismatch_checks->len; i++) {
        ok &= gtk_check_button_get_active(self->mismatch_checks->pdata[i]);
    }
    gtk_widget_set_sensitive(self->confirm_button, ok);
}

static void on_mismatch_toggled(GtkCheckButton *check, KondoRun *self)
{
    (void)check;
    update_confirm_button(self);
}

static void on_confirm_cancel(GtkButton *button, KondoRun *self)
{
    (void)button;
    close_modal(self);
    g_clear_pointer(&self->plan, kd_plan_free);
}

static void on_confirm_go(GtkButton *button, KondoRun *self)
{
    (void)button;
    close_modal(self);
    start_batch(self);
}

/* Fichiers supprimés, par logiciel : « Android Studio · AndroidStudio2024.1, .android… 14 ». */
static GtkWidget *files_detail(KondoRun *self)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(box, "cf-detail");
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        GString *names = g_string_new(NULL);
        guint count = 0;
        for (size_t j = 0; j < self->plan->count; j++) {
            const kd_op *op = &self->plan->ops[j];
            if (op->app != a->index || op->kind != KD_OP_DELETE_PATH || self->skip[j]) {
                continue;
            }
            count++;
            if (count <= 3) {
                g_autofree char *base = g_path_get_basename(op->target);
                g_string_append_printf(names, "%s%s", names->len ? ", " : "", base);
            }
        }
        if (count > 0) {
            g_autofree char *text = g_strdup_printf("%s · %s%s", a->name, names->str, count > 3 ? "…" : "");
            GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
            GtkWidget *l = label(text, "cf-detail-text", 0);
            gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
            gtk_widget_set_hexpand(l, TRUE);
            g_autofree char *n = g_strdup_printf("%u", count);
            gtk_box_append(GTK_BOX(row), l);
            gtk_box_append(GTK_BOX(row), label(n, "cf-detail-text", 1));
            gtk_box_append(GTK_BOX(box), row);
        }
        g_string_free(names, TRUE);
    }
    return box;
}

static void show_confirmation(KondoRun *self)
{
    PlanCounts c = count_plan(self);
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(card, "modal-card");
    gtk_widget_add_css_class(card, "confirm");
    gtk_widget_set_size_request(card, 760, -1);

    guint n = self->apps->len;
    g_autofree char *size = kondo_format_size(c.size);
    g_autofree char *title = g_strdup_printf(
        g_dngettext(NULL, "Supprimer %u logiciel (≈ %s)", "Supprimer %u logiciels (≈ %s)", n), n, size);
    gtk_box_append(GTK_BOX(card), label(title, "cf-title", 0));
    const char *lead = c.admin > 0 ? _("Une seule autorisation administrateur pour tout le lot. Voici exactement ce "
                                       "qui va se passer :")
                                   : _("Voici exactement ce qui va se passer :");
    GtkWidget *lead_label = label(lead, "cf-lead", 0);
    gtk_label_set_wrap(GTK_LABEL(lead_label), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(lead_label), 80);
    gtk_box_append(GTK_BOX(card), lead_label);

    GtkWidget *lines = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(lines, "cf-lines");
    const char *admin_mark = _("avec droits administrateur");
    self->mismatch_checks = g_ptr_array_new();

    /* Désinstalleurs officiels, avec leur niveau de confiance (F5.4). */
    for (size_t i = 0; i < self->plan->count; i++) {
        const kd_op *op = &self->plan->ops[i];
        if (op->kind != KD_OP_RUN_UNINSTALLER || self->skip[i]) {
            continue;
        }
        RunApp *a = app_for(self, op->app);
        g_autofree char *markup = op->needs_admin
                                      ? g_markup_printf_escaped(_("Lancer le désinstalleur officiel de %s "
                                                                  "<span foreground=\"#c2410c\" weight=\"600\">%s</span>"),
                                                                a ? a->name : "?", admin_mark)
                                      : g_markup_printf_escaped(_("Lancer le désinstalleur officiel de %s"),
                                                                a ? a->name : "?");
        g_autofree char *right = NULL;
        const char *css = NULL;
        if (op->trust == KD_TRUST_SIGNED) {
            right = g_strdup_printf(_("Signé %s"), op->detail ? op->detail : "");
        } else if (op->trust == KD_TRUST_MISMATCH) {
            right = g_strdup_printf(_("Signé par %s"), op->detail ? op->detail : "?");
            css = "cf-bad";
        } else {
            right = g_strdup(_("Éditeur non vérifié · demande de droits séparée"));
            css = "cf-warn";
        }
        gtk_box_append(GTK_BOX(lines), summary_line(markup, right, css, NULL));
        if (op->trust == KD_TRUST_MISMATCH) {
            /* Confirmation explicite : signataire différent de l'éditeur affiché. */
            g_autofree char *text = g_strdup_printf(_("Je confirme vouloir lancer ce désinstalleur, signé par %s et non "
                                                      "par l’éditeur de %s"),
                                                    op->detail ? op->detail : "?", a ? a->name : "?");
            GtkWidget *check = gtk_check_button_new_with_label(text);
            gtk_widget_add_css_class(check, "cf-bad-check");
            g_signal_connect(check, "toggled", G_CALLBACK(on_mismatch_toggled), self);
            g_ptr_array_add(self->mismatch_checks, check);
            gtk_box_append(GTK_BOX(lines), check);
        }
    }
    if (c.paths > 0) {
        g_autofree char *count = kondo_format_count(c.files);
        g_autofree char *markup = g_markup_printf_escaped(
            g_dngettext(NULL, "Supprimer %s fichier ou dossier", "Supprimer %s fichiers et dossiers", (gulong)c.files),
            count);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, NULL, NULL, files_detail(self)));
    }
    if (c.regkeys > 0) {
        g_autofree char *markup = g_markup_printf_escaped(
            g_dngettext(NULL, "Supprimer %u clé de registre — <span foreground=\"#15803d\">sauvegardée, réapplicable si besoin</span>",
                        "Supprimer %u clés de registre — <span foreground=\"#15803d\">sauvegardées, réapplicables si besoin</span>",
                        c.regkeys),
            c.regkeys);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, NULL, NULL, NULL));
    }
    if (c.services > 0) {
        g_autofree char *markup = g_markup_printf_escaped(
            g_dngettext(NULL, "Supprimer complètement %u service", "Supprimer complètement %u services", c.services),
            c.services);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, c.service_names->str, NULL, NULL));
    }
    if (c.tasks > 0) {
        g_autofree char *markup = g_markup_printf_escaped(
            g_dngettext(NULL, "Supprimer %u tâche planifiée", "Supprimer %u tâches planifiées", c.tasks), c.tasks);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, c.task_names->str, NULL, NULL));
    }
    if (c.launchd > 0) {
        g_autofree char *markup = g_markup_printf_escaped(
            g_dngettext(NULL, "Arrêter et supprimer %u lancement automatique — <span foreground=\"#15803d\">sauvegardé, réapplicable si besoin</span>",
                        "Arrêter et supprimer %u lancements automatiques — <span foreground=\"#15803d\">sauvegardés, réapplicables si besoin</span>",
                        c.launchd),
            c.launchd);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, NULL, NULL, NULL));
    }
    if (c.docks > 0) {
        g_autofree char *markup = g_markup_printf_escaped(
            _("Retirer %u icône(s) du Dock — <span foreground=\"#15803d\">préférences du Dock sauvegardées</span>"), c.docks);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, NULL, NULL, NULL));
    }
    if (c.receipts > 0) {
        g_autofree char *markup = g_markup_printf_escaped(
            g_dngettext(NULL, "Oublier %u reçu d’installation", "Oublier %u reçus d’installation", c.receipts), c.receipts);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, NULL, NULL, NULL));
    }
    if (c.admin > 0) {
        g_autofree char *markup = g_markup_printf_escaped(
            g_dngettext(NULL, "<span foreground=\"#c2410c\" weight=\"600\">%u opération %s</span>",
                        "<span foreground=\"#c2410c\" weight=\"600\">%u opérations %s</span>", c.admin),
            c.admin, admin_mark);
        gtk_box_append(GTK_BOX(lines), summary_line(markup, NULL, NULL, NULL));
    }
    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroller), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroller), 360);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), lines);
    gtk_box_append(GTK_BOX(card), scroller);

    /* Ce que Kondo laisse en place. */
    GtkWidget *untouched = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(untouched, "cf-untouched");
    gtk_box_append(GTK_BOX(untouched), label(_("Kondo n’y touchera pas"), "cf-section", 0));
    gint64 kept = 0;
    guint uncertain = 0;
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        kept += a->kept;
        const kd_leftovers *l = kondo_item_get_leftovers(a->item);
        for (size_t j = 0; l != NULL && j < l->count; j++) {
            if (l->items[j].confidence == KD_CONFIDENCE_UNCERTAIN && !kondo_item_get_checked(a->item, (guint)j)) {
                uncertain++;
            }
        }
    }
    if (kept > 0) {
        g_autofree char *k = kondo_format_size(kept);
        g_autofree char *text = g_strdup_printf(_("Tes données personnelles gardées (%s), selon ton réglage"), k);
        gtk_box_append(GTK_BOX(untouched), label(text, "cf-untouched-line", 0));
    }
    if (uncertain > 0) {
        g_autofree char *text = g_strdup_printf(
            g_dngettext(NULL, "%u élément incertain que tu as laissé décoché", "%u éléments incertains que tu as laissés décochés",
                        uncertain),
            uncertain);
        gtk_box_append(GTK_BOX(untouched), label(text, "cf-untouched-line", 0));
    }
    gtk_box_append(GTK_BOX(untouched),
                   label(on_mac() ? _("Les préférences et services supprimés, sauvegardés dans le journal avant suppression")
                                  : _("Les clés de registre, sauvegardées en .reg dans le journal avant suppression"),
                         "cf-untouched-line", 0));
    gtk_box_append(GTK_BOX(card), untouched);

    GtkWidget *warning = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(warning, "cf-warning");
    GtkWidget *wicon = gtk_image_new_from_icon_name("kondo-triangle-alert-symbolic");
    gtk_widget_set_valign(wicon, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(warning), wicon);
    GtkWidget *wtext = label(on_mac() ? _("Action définitive : tout ce qui est listé va disparaître, sans retour en "
                                          "arrière possible. Seuls les préférences et les services sont sauvegardés et "
                                          "réapplicables.")
                                      : _("Action définitive : tout ce qui est listé va disparaître, sans retour en "
                                          "arrière possible. Seules les clés de registre sont sauvegardées et "
                                          "réapplicables."),
                             NULL, 0);
    gtk_label_set_wrap(GTK_LABEL(wtext), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(wtext), 80);
    gtk_widget_set_hexpand(wtext, TRUE);
    gtk_box_append(GTK_BOX(warning), wtext);
    gtk_box_append(GTK_BOX(card), warning);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(buttons, "cf-buttons");
    gtk_box_append(GTK_BOX(buttons), hspacer());
    GtkWidget *cancel = gtk_button_new_with_label(_("Annuler"));
    gtk_widget_add_css_class(cancel, "rv-button");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_confirm_cancel), self);
    gtk_box_append(GTK_BOX(buttons), cancel);
    const char *go_text = c.admin == 0 ? _("Tout supprimer")
                          : on_mac()   ? _("Tout supprimer et confirmer avec Touch ID")
                                       : _("Tout supprimer et demander les droits à Windows");
    self->confirm_button = gtk_button_new_with_label(go_text);
    gtk_widget_add_css_class(self->confirm_button, "primary");
    g_signal_connect(self->confirm_button, "clicked", G_CALLBACK(on_confirm_go), self);
    gtk_box_append(GTK_BOX(buttons), self->confirm_button);
    gtk_box_append(GTK_BOX(card), buttons);

    open_modal(self, card);
    update_confirm_button(self);
    gtk_widget_grab_focus(cancel);
    g_string_free(c.service_names, TRUE);
    g_string_free(c.task_names, TRUE);
}

/* ---------- Service administrateur macOS (ADR-026, maquette Mac) ---------- */

static gboolean plan_needs_admin(KondoRun *self)
{
    for (size_t i = 0; i < self->plan->count; i++) {
        if (!self->skip[i] && admin_route(&self->plan->ops[i])) {
            return TRUE;
        }
    }
    return FALSE;
}

static void stop_approval_timer(KondoRun *self)
{
    if (self->approval_timer != 0) {
        g_source_remove(self->approval_timer);
        self->approval_timer = 0;
    }
}

static gboolean poll_approval(gpointer data)
{
    KondoRun *self = data;
    if (kd_admin_service_status() != KD_SERVICE_ENABLED) {
        return G_SOURCE_CONTINUE;
    }
    self->approval_timer = 0;
    show_confirmation(self); /* Kondo détecte l'autorisation tout seul */
    return G_SOURCE_REMOVE;
}

static void on_approval_cancel(GtkButton *button, KondoRun *self)
{
    (void)button;
    stop_approval_timer(self);
    close_modal(self);
    g_clear_pointer(&self->plan, kd_plan_free);
}

static void on_approval_open(GtkButton *button, KondoRun *self)
{
    (void)button;
    (void)self;
    kd_admin_open_approval_settings();
}

static void show_approval(KondoRun *self)
{
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(card, "modal-card");
    gtk_widget_add_css_class(card, "approval");
    gtk_widget_set_size_request(card, 560, -1);
    gtk_box_append(GTK_BOX(card), label(_("Autorise le service de Kondo dans macOS"), "cf-title", 0));
    GtkWidget *lead = label(_("Pour supprimer ce qui demande les droits administrateur, Kondo passe par un petit service "
                              "que macOS te demande d’autoriser une seule fois."),
                            "cf-lead", 0);
    gtk_label_set_wrap(GTK_LABEL(lead), TRUE);
    gtk_box_append(GTK_BOX(card), lead);
    GtkWidget *path = label(_("Réglages Système › Général › Ouverture et extensions › Kondo · Autoriser en arrière-plan"),
                            "ap-path", 0);
    gtk_label_set_wrap(GTK_LABEL(path), TRUE);
    gtk_box_append(GTK_BOX(card), path);
    const char *facts[][2] = {
        {"kondo-lock-symbolic", N_("Il n’agit que sur un lot que tu as confirmé, après Touch ID ou ton mot de passe, à chaque lot.")},
        {"kondo-x-symbolic", N_("Il ne fait rien d’autre : il reste installé, mais attend sans rien faire entre deux lots.")},
        {"kondo-trash-2-symbolic", N_("Tu peux le retirer quand tu veux, dans Paramètres de Kondo › Sécurité.")},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(facts); i++) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_widget_add_css_class(row, "ap-fact");
        gtk_box_append(GTK_BOX(row), gtk_image_new_from_icon_name(facts[i][0]));
        GtkWidget *t = label(_(facts[i][1]), NULL, 0);
        gtk_label_set_wrap(GTK_LABEL(t), TRUE);
        gtk_widget_set_hexpand(t, TRUE);
        gtk_box_append(GTK_BOX(row), t);
        gtk_box_append(GTK_BOX(card), row);
    }
    GtkWidget *wait = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(wait, "ap-wait");
    GtkWidget *spinner = gtk_spinner_new();
    gtk_spinner_start(GTK_SPINNER(spinner));
    gtk_box_append(GTK_BOX(wait), spinner);
    gtk_box_append(GTK_BOX(wait), markup_label(_("<span weight=\"500\">En attente de ton autorisation…</span> Kondo la "
                                                 "détecte tout seul et passe ensuite à la confirmation."),
                                               NULL));
    gtk_box_append(GTK_BOX(card), wait);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(buttons, "cf-buttons");
    gtk_box_append(GTK_BOX(buttons), hspacer());
    GtkWidget *cancel = gtk_button_new_with_label(_("Annuler"));
    gtk_widget_add_css_class(cancel, "rv-button");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_approval_cancel), self);
    gtk_box_append(GTK_BOX(buttons), cancel);
    GtkWidget *open = gtk_button_new_with_label(_("Ouvrir les Réglages"));
    gtk_widget_add_css_class(open, "primary");
    g_signal_connect(open, "clicked", G_CALLBACK(on_approval_open), self);
    gtk_box_append(GTK_BOX(buttons), open);
    gtk_box_append(GTK_BOX(card), buttons);
    open_modal(self, card);
    stop_approval_timer(self);
    self->approval_timer = g_timeout_add(1000, poll_approval, self);
}

static void on_unavailable_answer(GObject *source, GAsyncResult *result, gpointer data)
{
    KondoRun *self = data;
    int button = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL);
    if (button != 1) {
        g_clear_pointer(&self->plan, kd_plan_free);
        return;
    }
    /* Continuer sans les opérations qui demandent les droits. */
    for (size_t i = 0; i < self->plan->count; i++) {
        if (admin_route(&self->plan->ops[i])) {
            self->skip[i] = TRUE;
        }
    }
    show_confirmation(self);
}

void kondo_run_confirm(KondoRun *self, GtkWindow *parent, kd_plan *plan, GPtrArray *items)
{
    if (self->busy) {
        kd_plan_free(plan);
        return;
    }
    kd_plan_free(self->plan);
    self->plan = plan;
    g_free(self->skip);
    self->skip = g_new0(gboolean, plan->count ? plan->count : 1);
    g_ptr_array_set_size(self->items, 0);
    g_ptr_array_set_size(self->apps, 0);
    if (self->mismatch_checks != NULL) {
        g_ptr_array_unref(self->mismatch_checks);
        self->mismatch_checks = NULL;
    }
    for (guint i = 0; i < items->len; i++) {
        KondoItem *item = items->pdata[i];
        g_ptr_array_add(self->items, g_object_ref(item));
        RunApp *a = g_new0(RunApp, 1);
        a->item = g_object_ref(item);
        a->index = kondo_item_get_index(item);
        a->name = g_strdup(kondo_item_get_app(item)->name);
        const kd_leftovers *l = kondo_item_get_leftovers(item);
        for (size_t j = 0; l != NULL && j < l->count; j++) {
            if (l->items[j].personal && !kondo_item_get_checked(item, (guint)j) && l->items[j].size > 0) {
                a->kept += l->items[j].size;
            }
        }
        for (size_t j = 0; j < plan->count; j++) {
            if (plan->ops[j].app == a->index && plan->ops[j].size > 0) {
                a->planned += plan->ops[j].size;
            }
        }
        g_ptr_array_add(self->apps, a);
    }

    /* Sur Mac, le service administrateur doit être autorisé une fois (ADR-026). */
    if (on_mac() && plan_needs_admin(self)) {
        kd_service_status status = kd_admin_service_status();
        if (status == KD_SERVICE_NOT_REGISTERED) {
            kd_admin_service_register();
            status = kd_admin_service_status();
        }
        if (status == KD_SERVICE_REQUIRES_APPROVAL || status == KD_SERVICE_NOT_REGISTERED) {
            show_approval(self);
            return;
        }
        if (status == KD_SERVICE_UNAVAILABLE) {
            GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", _("Droits administrateur indisponibles"));
            gtk_alert_dialog_set_detail(dialog, _("Les opérations qui demandent les droits passent par le service de "
                                                  "Kondo, qui n’existe que dans Kondo.app signé. Tu peux continuer "
                                                  "sans elles : elles seront laissées en place et signalées."));
            const char *buttons[] = {_("Annuler"), _("Continuer sans elles"), NULL};
            gtk_alert_dialog_set_buttons(dialog, buttons);
            gtk_alert_dialog_set_cancel_button(dialog, 0);
            gtk_alert_dialog_choose(dialog, parent, NULL, on_unavailable_answer, self);
            g_object_unref(dialog);
            return;
        }
    }
    show_confirmation(self);
}

/* ---------- Thread du lot ---------- */

typedef enum {
    EV_BATCH,     /* lot créé : dossier du journal */
    EV_ABORT,     /* lot annulé avant toute action (droits refusés…) */
    EV_APP_START,
    EV_ACTION,    /* ligne du volet « Actions en direct » */
    EV_PROGRESS,  /* octets supprimés */
    EV_APP_DONE,
    EV_ASK_BUSY,  /* app toujours ouverte (F4.6) */
    EV_DONE,
} EventType;

typedef struct {
    KondoRun *run;
    EventType type;
    size_t app;
    gint64 bytes;
    int status;
    char *verb;
    char *text;
} RunEvent;

static gboolean deliver_event(gpointer data);

static void post(KondoRun *self, EventType type, size_t app, gint64 bytes, int status, const char *verb, const char *text)
{
    RunEvent *ev = g_new0(RunEvent, 1);
    ev->run = self;
    ev->type = type;
    ev->app = app;
    ev->bytes = bytes;
    ev->status = status;
    ev->verb = g_strdup(verb);
    ev->text = g_strdup(text);
    g_idle_add(deliver_event, ev);
}

static const char *verb_for(const char *action)
{
    if (g_strcmp0(action, "deleted") == 0) {
        return _("Supprimé");
    }
    if (g_strcmp0(action, "launched") == 0) {
        return _("Lancé");
    }
    if (g_strcmp0(action, "uninstalled") == 0) {
        return _("Désinstallé");
    }
    if (g_strcmp0(action, "stopped-deleted") == 0) {
        return _("Arrêté, supprimé");
    }
    if (g_strcmp0(action, "quit") == 0) {
        return _("Fermé");
    }
    if (g_strcmp0(action, "absent") == 0) {
        return _("Déjà absent");
    }
    return action;
}

typedef struct {
    KondoRun *run;
    size_t app;
    kd_db *db;
    int64_t batch;
    const char *app_name;
} ReportCtx;

static void on_report(const kd_op *op, const char *action, const char *location, int64_t freed, void *user)
{
    ReportCtx *ctx = user;
    if (freed > 0) {
        g_mutex_lock(&ctx->run->lock);
        ctx->run->thread_freed += freed;
        g_mutex_unlock(&ctx->run->lock);
        post(ctx->run, EV_PROGRESS, ctx->app, freed, 0, NULL, NULL);
    }
    if (g_strcmp0(action, "progress") == 0) {
        return;
    }
    const char *where = location ? location : op->target;
    g_autofree char *shown = (op->kind == KD_OP_DELETE_PATH || op->kind == KD_OP_DELETE_LAUNCHD)
                                 ? kondo_shorten_path(where)
                                 : g_strdup(where);
    post(ctx->run, EV_ACTION, ctx->app, 0, 0, verb_for(action), shown);
    if (ctx->db != NULL) {
        kd_db_log(ctx->db, ctx->batch, ctx->app_name, action, where, op->size, "ok");
    }
}

/* Pose la question « app toujours ouverte » à l'interface et attend la réponse :
 * 1 = forcer la fermeture, 0 = passer au suivant. */
static int ask_busy(KondoRun *self, size_t app)
{
    g_mutex_lock(&self->lock);
    self->answer = -1;
    post(self, EV_ASK_BUSY, app, 0, 0, NULL, NULL);
    while (self->answer < 0) {
        g_cond_wait(&self->cond, &self->lock);
    }
    int answer = self->answer;
    g_mutex_unlock(&self->lock);
    return answer;
}

/* Exécute les opérations d'un logiciel. Renvoie FALSE si l'app est restée
 * ouverte et que l'utilisateur a choisi de passer au suivant (F4.6). */
static gboolean run_app(KondoRun *self, RunApp *a, kd_admin *admin, kd_db *db, int64_t batch, gboolean last_chance,
                        size_t *seq)
{
    ReportCtx ctx = {self, a->index, db, batch, a->name};
    for (size_t i = 0; i < self->plan->count; i++) {
        const kd_op *op = &self->plan->ops[i];
        if (op->app != a->index) {
            continue;
        }
        if (self->skip[i]) {
            post(self, EV_ACTION, a->index, 0, 0, _("Laissé"), op->target);
            continue;
        }
        int64_t step = 0;
        if (db != NULL) {
            kd_db_step_begin(db, batch, (*seq)++, op, &step);
        }
        /* Sauvegarde d'abord : sans elle, rien n'est supprimé (F7.2). */
        kd_status st = self->batch_dir ? kd_op_backup(op, self->batch_dir) : KD_OK;
        if (st == KD_OK && (op->kind == KD_OP_DELETE_REGKEY || op->kind == KD_OP_DELETE_LAUNCHD ||
                            op->kind == KD_OP_DELETE_SERVICE || op->kind == KD_OP_DELETE_TASK)) {
            g_atomic_int_inc((gint *)&self->backups);
        }
        if (st == KD_OK) {
            if (op->kind == KD_OP_QUIT_APP) {
                st = kd_op_execute(op, NULL, on_report, &ctx, NULL);
                if (st == KD_ERR_BUSY) {
                    int answer = ask_busy(self, a->index);
                    if (answer == 1) {
                        kd_app_force_quit(op->target);
                        g_usleep(G_USEC_PER_SEC);
                        st = kd_op_execute(op, NULL, on_report, &ctx, NULL);
                    } else if (!last_chance) {
                        if (db != NULL) {
                            kd_db_step_end(db, step, "deferred", "app toujours ouverte");
                        }
                        return FALSE; /* on y revient à la fin du lot */
                    }
                }
            } else if (admin_route(op)) {
                int64_t freed = 0;
                st = admin ? kd_admin_execute(admin, op, on_report, &ctx, &freed) : KD_ERR_REFUSED;
                if (st == KD_OK) {
                    post(self, EV_ACTION, a->index, 0, 0, verb_for(op->kind == KD_OP_RUN_UNINSTALLER ? "uninstalled" : "deleted"),
                         op->target);
                }
            } else {
                const kd_inventory *inv = kondo_item_get_inventory(a->item);
                st = kd_op_execute(op, &inv->apps[a->index], on_report, &ctx, NULL);
            }
        }
        const char *error = st == KD_OK ? NULL
                            : (admin_route(op) && admin == NULL) ? _("droits administrateur indisponibles")
                                                                 : kd_last_error();
        if (st != KD_OK) {
            a->errors++;
            g_free(a->last_error);
            a->last_error = g_strdup(error);
            post(self, EV_ACTION, a->index, 0, 1, _("Erreur"), error);
            if (db != NULL) {
                kd_db_log(db, batch, a->name, "error", op->target, op->size, error);
            }
        }
        if (db != NULL) {
            kd_db_step_end(db, step, st == KD_OK ? "done" : "failed", error);
        }
    }
    return TRUE;
}

static void batch_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
    (void)task;
    (void)source;
    (void)cancellable;
    KondoRun *self = data;
    kd_db *db = NULL;
    int64_t batch = 0;
    if (kd_db_open_default(&db) == KD_OK && kd_db_batch_begin(db, &batch) == KD_OK) {
        char *dir = NULL;
        if (kd_batch_dir(batch, &dir) == KD_OK) {
            post(self, EV_BATCH, 0, batch, 0, NULL, dir);
            self->batch_dir = g_strdup(dir); /* lu seulement par ce thread jusqu'à EV_DONE */
            free(dir);
        }
    }

    /* Une seule demande de droits pour tout le lot (F5.1). */
    kd_admin *admin = NULL;
    if (plan_needs_admin(self)) {
        kd_status st = kd_admin_open(&admin);
        if (st != KD_OK) {
            post(self, EV_ABORT, 0, 0, st, NULL, kd_last_error());
            if (db != NULL) {
                kd_db_batch_end(db, batch, st == KD_ERR_CANCELLED ? "cancelled" : "failed", 0);
                kd_db_close(db);
            }
            return;
        }
    }

    size_t seq = 1;
    GPtrArray *deferred = g_ptr_array_new();
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        if (self->stop_after) {
            post(self, EV_APP_DONE, a->index, 0, APP_SKIPPED, NULL, NULL);
            continue;
        }
        post(self, EV_APP_START, a->index, 0, 0, NULL, NULL);
        if (!run_app(self, a, admin, db, batch, FALSE, &seq)) {
            g_ptr_array_add(deferred, a);
            post(self, EV_APP_DONE, a->index, 0, APP_WAITING, NULL, _("Toujours ouvert : Kondo y reviendra à la fin"));
            continue;
        }
        post(self, EV_APP_DONE, a->index, 0, a->errors ? APP_ERROR : APP_DONE, NULL, a->last_error);
    }
    /* Apps restées ouvertes : une seconde chance en fin de lot (F4.6). */
    for (guint i = 0; i < deferred->len && !self->stop_after; i++) {
        RunApp *a = deferred->pdata[i];
        post(self, EV_APP_START, a->index, 0, 0, NULL, NULL);
        run_app(self, a, admin, db, batch, TRUE, &seq);
        post(self, EV_APP_DONE, a->index, 0, a->errors ? APP_ERROR : APP_DONE, NULL, a->last_error);
    }
    g_ptr_array_unref(deferred);

    g_mutex_lock(&self->lock);
    gint64 freed = self->thread_freed;
    g_mutex_unlock(&self->lock);
    if (db != NULL) {
        kd_db_batch_end(db, batch, self->stop_after ? "stopped" : "done", freed);
        kd_db_close(db);
    }
    post(self, EV_DONE, 0, 0, 0, NULL, NULL);

    /* Action de fin de lot (F4.10) ; « fermer Kondo » est géré par l'interface. */
    kd_end_action end = (kd_end_action)g_atomic_int_get(&self->end_action);
    if (end == KD_END_SLEEP || end == KD_END_RESTART || end == KD_END_SHUTDOWN) {
        g_usleep(5 * G_USEC_PER_SEC); /* le temps de voir le ticket */
        if (admin != NULL) {
            kd_admin_end_action(admin, end);
        } else if (on_mac() && end != KD_END_SLEEP) {
            kd_admin *a2 = NULL;
            if (kd_admin_open(&a2) == KD_OK) {
                kd_admin_end_action(a2, end);
                kd_admin_close(a2);
            }
        } else {
            kd_end_action_run(end);
        }
    }
    kd_admin_close(admin);
}

static void start_batch(KondoRun *self)
{
    self->busy = TRUE;
    self->stop_after = 0;
    self->thread_freed = 0;
    self->freed = 0;
    self->actions = 0;
    self->backups = 0;
    self->cancelled = FALSE;
    g_clear_pointer(&self->abort_message, g_free);
    g_clear_pointer(&self->batch_dir, g_free);
    self->planned = 0;
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        a->state = APP_WAITING;
        a->freed = 0;
        a->errors = 0;
        self->planned += a->planned;
    }
    self->started_at = g_get_real_time() / G_USEC_PER_SEC;
    show_progress(self);
    if (self->started != NULL) {
        self->started(self->data);
    }
    g_autoptr(GTask) task = g_task_new(NULL, NULL, NULL, NULL);
    g_task_set_task_data(task, self, NULL);
    g_task_run_in_thread(task, batch_thread);
}

/* ---------- Progression (maquette 04, F4.7) ---------- */

static const char *state_text(AppState state)
{
    switch (state) {
    case APP_RUNNING:
        return _("En cours");
    case APP_DONE:
        return _("Terminé");
    case APP_ERROR:
        return _("Erreur");
    case APP_SKIPPED:
        return _("Non touché");
    default:
        return _("En attente");
    }
}

static void update_app_row(RunApp *a)
{
    gtk_label_set_label(GTK_LABEL(a->state_label), state_text(a->state));
    const char *classes[] = {"waiting", "running", "done", "error", "skipped"};
    for (int i = 0; i < 5; i++) {
        gtk_widget_remove_css_class(a->state_label, classes[i]);
    }
    gtk_widget_add_css_class(a->state_label, classes[a->state]);
    g_autofree char *freed = kondo_format_size(a->freed);
    g_autofree char *planned = kondo_format_size(a->planned);
    g_autofree char *markup = NULL;
    if (a->state == APP_DONE || a->state == APP_ERROR) {
        markup = g_markup_printf_escaped("<span weight=\"500\">%s</span> <span foreground=\"#737373\">%s</span>", freed,
                                         _("libérés"));
    } else {
        markup = g_markup_printf_escaped("<span weight=\"500\">%s</span> <span foreground=\"#737373\">%s %s</span>", freed,
                                         _("sur"), planned);
    }
    gtk_label_set_markup(GTK_LABEL(a->size_label), markup);
    gtk_widget_set_visible(a->bar, a->state == APP_RUNNING);
    if (a->planned > 0) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->bar), MIN(1.0, (double)a->freed / (double)a->planned));
    }
    if (a->state == APP_ERROR && a->last_error != NULL) {
        gtk_label_set_label(GTK_LABEL(a->detail_label), a->last_error);
    }
}

static void update_totals(KondoRun *self)
{
    guint done = 0;
    AppState current = APP_WAITING;
    const char *current_name = NULL, *next_name = NULL;
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        if (a->state == APP_DONE || a->state == APP_ERROR || a->state == APP_SKIPPED) {
            done++;
        } else if (a->state == APP_RUNNING) {
            current = APP_RUNNING;
            current_name = a->name;
        } else if (current == APP_RUNNING && next_name == NULL) {
            next_name = a->name;
        }
    }
    double fraction = self->planned > 0 ? MIN(1.0, (double)self->freed / (double)self->planned)
                                        : (double)done / MAX(1, self->apps->len);
    if (!self->busy) {
        fraction = 1.0;
    }
    g_autofree char *percent = g_strdup_printf("%d %%", (int)(fraction * 100));
    gtk_label_set_label(GTK_LABEL(self->percent), percent);
    g_autofree char *count = g_strdup_printf(_("%u sur %u terminés"), done, self->apps->len);
    gtk_label_set_label(GTK_LABEL(self->count), count);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(self->bar), fraction);
    g_autofree char *freed = kondo_format_size(self->freed);
    g_autofree char *planned = kondo_format_size(self->planned);
    g_autofree char *markup = g_markup_printf_escaped(
        "<span weight=\"500\">%s</span> <span foreground=\"#737373\">%s ≈ %s</span>", freed, _("libérés sur"), planned);
    gtk_label_set_markup(GTK_LABEL(self->freed_label), markup);

    /* Temps restant estimé d'après le débit observé. */
    gint64 now = g_get_real_time() / G_USEC_PER_SEC;
    gint64 elapsed = now - self->started_at;
    g_autofree char *remaining = NULL;
    if (!self->busy) {
        remaining = g_strdup(_("Terminé"));
    } else if (elapsed >= 5 && self->freed > 0 && self->planned > self->freed) {
        gint64 left = (gint64)((double)(self->planned - self->freed) * (double)elapsed / (double)self->freed);
        remaining = left < 60 ? g_strdup(_("Moins d’une minute restante"))
                              : g_strdup_printf(_("Environ %d min restantes"), (int)((left + 59) / 60));
    } else {
        remaining = g_strdup(_("Calcul du temps restant…"));
    }
    gtk_label_set_label(GTK_LABEL(self->subtitle), remaining);

    /* « Arrêter après X » : termine proprement le logiciel en cours (F4.7). */
    if (current_name != NULL && self->busy) {
        g_autofree char *stop = g_strdup_printf(_("Arrêter après %s"), current_name);
        gtk_label_set_label(GTK_LABEL(self->stop_label), stop);
        g_autofree char *note = next_name
                                    ? g_strdup_printf(_("%s sera terminé proprement. %s ne sera pas touché."), current_name,
                                                      next_name)
                                    : g_strdup_printf(_("%s sera terminé proprement."), current_name);
        gtk_label_set_label(GTK_LABEL(self->stop_note), note);
    }
    gtk_widget_set_sensitive(self->stop_button, self->busy && !self->stop_after);
    if (!self->busy) {
        guint n = self->apps->len;
        g_autofree char *title = g_strdup_printf(
            g_dngettext(NULL, "Désinstallation terminée · %u logiciel", "Désinstallation terminée · %u logiciels", n), n);
        gtk_label_set_label(GTK_LABEL(self->title), title);
    }
}

static void add_live_line(KondoRun *self, const char *verb, const char *text, gboolean error)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_add_css_class(row, "live-row");
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree char *time = g_date_time_format(now, "%H:%M:%S");
    GtkWidget *t = label(time, "live-time", 0);
    gtk_widget_set_size_request(t, 60, -1);
    GtkWidget *v = label(verb, "live-verb", 0);
    gtk_widget_set_size_request(v, 150, -1);
    if (error) {
        gtk_widget_add_css_class(v, "error");
    }
    GtkWidget *x = label(text, "live-text", 0);
    gtk_label_set_ellipsize(GTK_LABEL(x), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_hexpand(x, TRUE);
    gtk_widget_set_tooltip_text(x, text);
    gtk_box_append(GTK_BOX(row), t);
    gtk_box_append(GTK_BOX(row), v);
    gtk_box_append(GTK_BOX(row), x);
    gtk_box_prepend(GTK_BOX(self->live_list), row); /* la plus récente en haut */
    /* On garde les 200 dernières lignes à l'écran ; tout est dans le journal. */
    GtkWidget *last = gtk_widget_get_last_child(self->live_list);
    if (++self->actions > 200 && last != NULL) {
        gtk_box_remove(GTK_BOX(self->live_list), last);
    }
    g_autofree char *count = g_strdup_printf(g_dngettext(NULL, "%u action", "%u actions", self->actions), self->actions);
    gtk_label_set_label(GTK_LABEL(self->live_count), count);
}

static void on_busy_answer(GObject *source, GAsyncResult *result, gpointer data)
{
    KondoRun *self = data;
    int button = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL);
    g_mutex_lock(&self->lock);
    self->answer = button == 1 ? 1 : 0;
    g_cond_signal(&self->cond);
    g_mutex_unlock(&self->lock);
}

static gboolean deliver_event(gpointer data)
{
    RunEvent *ev = data;
    KondoRun *self = ev->run;
    RunApp *a = app_for(self, ev->app);
    switch (ev->type) {
    case EV_BATCH:
        self->batch_id = ev->bytes;
        break;
    case EV_ABORT:
        self->busy = FALSE;
        self->cancelled = TRUE;
        self->abort_message = g_strdup(ev->text);
        self->ended_at = g_get_real_time() / G_USEC_PER_SEC;
        show_ticket(self);
        break;
    case EV_APP_START:
        if (a != NULL) {
            a->state = APP_RUNNING;
            update_app_row(a);
        }
        break;
    case EV_ACTION:
        add_live_line(self, ev->verb, ev->text ? ev->text : "", ev->status != 0);
        break;
    case EV_PROGRESS:
        self->freed += ev->bytes;
        if (a != NULL) {
            a->freed += ev->bytes;
            update_app_row(a);
        }
        break;
    case EV_APP_DONE:
        if (a != NULL) {
            a->state = (AppState)ev->status;
            if (ev->text != NULL && a->state == APP_WAITING) {
                gtk_label_set_label(GTK_LABEL(a->detail_label), ev->text);
            }
            update_app_row(a);
        }
        break;
    case EV_ASK_BUSY: {
        g_autofree char *title = g_strdup_printf(_("%s est toujours ouvert"), a ? a->name : "?");
        GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", title);
        gtk_alert_dialog_set_detail(dialog, _("Kondo lui a demandé de se fermer trois fois. Tu peux forcer sa fermeture "
                                              "(les documents non enregistrés seront perdus) ou passer au logiciel "
                                              "suivant : Kondo y reviendra à la fin du lot."));
        const char *buttons[] = {_("Passer au suivant"), _("Forcer la fermeture"), NULL};
        gtk_alert_dialog_set_buttons(dialog, buttons);
        gtk_alert_dialog_set_cancel_button(dialog, 0);
        gtk_alert_dialog_choose(dialog, GTK_WINDOW(gtk_widget_get_root(self->content)), NULL, on_busy_answer, self);
        g_object_unref(dialog);
        break;
    }
    case EV_DONE:
        self->busy = FALSE;
        self->ended_at = g_get_real_time() / G_USEC_PER_SEC;
        update_totals(self);
        show_ticket(self);
        break;
    }
    if (self->content != NULL && ev->type != EV_DONE && ev->type != EV_ABORT) {
        update_totals(self);
    }
    g_free(ev->verb);
    g_free(ev->text);
    g_free(ev);
    return G_SOURCE_REMOVE;
}

static void on_stop_clicked(GtkButton *button, KondoRun *self)
{
    (void)button;
    self->stop_after = 1;
    gtk_widget_set_sensitive(self->stop_button, FALSE);
    gtk_label_set_label(GTK_LABEL(self->stop_note), _("Le lot s’arrêtera après le logiciel en cours."));
}

static void on_end_action_changed(GtkDropDown *dropdown, GParamSpec *pspec, KondoRun *self)
{
    (void)pspec;
    g_atomic_int_set(&self->end_action, (int)gtk_drop_down_get_selected(dropdown));
}

static void on_live_toggle(GtkButton *button, KondoRun *self)
{
    (void)button;
    gboolean open = !gtk_revealer_get_reveal_child(GTK_REVEALER(self->live_revealer));
    gtk_revealer_set_reveal_child(GTK_REVEALER(self->live_revealer), open);
    gtk_image_set_from_icon_name(GTK_IMAGE(self->live_chevron),
                                 open ? "kondo-chevron-down-symbolic" : "kondo-chevron-right-symbolic");
    /* Dernier état choisi, mémorisé (F4.7). */
    kd_db *db = NULL;
    if (kd_db_open_default(&db) == KD_OK) {
        kd_db_setting_set(db, "progress.live_open", open ? "1" : "0");
        kd_db_close(db);
    }
}

static GtkWidget *app_row(RunApp *a)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_add_css_class(row, "run-app");
    GtkWidget *icon = gtk_overlay_new();
    gtk_widget_add_css_class(icon, "rv-icon");
    gtk_widget_set_size_request(icon, 40, 40);
    gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
    gunichar first = g_unichar_toupper(g_utf8_get_char_validated(a->name, -1));
    char initial[8] = {0};
    if (first != (gunichar)-1 && first != (gunichar)-2) {
        g_unichar_to_utf8(first, initial);
    }
    gtk_overlay_set_child(GTK_OVERLAY(icon), label(initial, "initial", 0.5));
    GdkPaintable *paintable = kondo_item_get_icon(a->item);
    if (paintable != NULL) {
        GtkWidget *picture = gtk_picture_new_for_paintable(paintable);
        gtk_picture_set_content_fit(GTK_PICTURE(picture), GTK_CONTENT_FIT_CONTAIN);
        gtk_overlay_add_overlay(GTK_OVERLAY(icon), picture);
    }
    gtk_box_append(GTK_BOX(row), icon);
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(names, TRUE);
    gtk_widget_set_valign(names, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(names), label(a->name, "run-app-name", 0));
    a->detail_label = label(a->kept > 0 ? _("Tes données personnelles sont gardées") : "", "run-app-detail", 0);
    gtk_label_set_ellipsize(GTK_LABEL(a->detail_label), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(names), a->detail_label);
    a->bar = gtk_progress_bar_new();
    gtk_widget_add_css_class(a->bar, "run-app-bar");
    gtk_widget_set_size_request(a->bar, 420, -1);
    gtk_widget_set_halign(a->bar, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(names), a->bar);
    gtk_box_append(GTK_BOX(row), names);
    a->size_label = label(NULL, "run-app-size", 1);
    gtk_box_append(GTK_BOX(row), a->size_label);
    a->state_label = label(NULL, "run-state", 0.5);
    gtk_widget_set_valign(a->state_label, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(row), a->state_label);
    return row;
}

static void show_progress(KondoRun *self)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(self->apps_box)) != NULL) {
        gtk_box_remove(GTK_BOX(self->apps_box), child);
    }
    while ((child = gtk_widget_get_first_child(self->live_list)) != NULL) {
        gtk_box_remove(GTK_BOX(self->live_list), child);
    }
    guint n = self->apps->len;
    g_autofree char *title = g_strdup_printf(
        g_dngettext(NULL, "Désinstallation en cours · %u logiciel", "Désinstallation en cours · %u logiciels", n), n);
    gtk_label_set_label(GTK_LABEL(self->title), title);
    for (guint i = 0; i < n; i++) {
        RunApp *a = self->apps->pdata[i];
        gtk_box_append(GTK_BOX(self->apps_box), app_row(a));
        update_app_row(a);
    }
    gtk_label_set_label(GTK_LABEL(self->live_count), _("0 action"));

    /* Volet ouvert la première fois, puis dans le dernier état choisi (F4.7). */
    gboolean open = TRUE;
    int end = KD_END_NOTHING;
    kd_db *db = NULL;
    char *value = NULL;
    if (kd_db_open_default(&db) == KD_OK) {
        if (kd_db_setting_get(db, "progress.live_open", &value) == KD_OK) {
            open = g_strcmp0(value, "0") != 0;
            free(value);
        }
        /* Action de fin de lot : celle des paramètres, modifiable pendant le lot (F4.10). */
        end = kondo_pref_int(db, KONDO_PREF_END_ACTION, KD_END_NOTHING);
        kd_db_close(db);
    }
    if (end < KD_END_NOTHING || end > KD_END_SHUTDOWN) {
        end = KD_END_NOTHING;
    }
    gtk_drop_down_set_selected(GTK_DROP_DOWN(self->end_dropdown), (guint)end);
    g_atomic_int_set(&self->end_action, end);
    gtk_revealer_set_reveal_child(GTK_REVEALER(self->live_revealer), open);
    gtk_image_set_from_icon_name(GTK_IMAGE(self->live_chevron),
                                 open ? "kondo-chevron-down-symbolic" : "kondo-chevron-right-symbolic");
    update_totals(self);
}

static void build_progress(KondoRun *self)
{
    self->content = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->content), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(page, "run-page");
    gtk_widget_set_size_request(page, 1004, -1);
    gtk_widget_set_halign(page, GTK_ALIGN_CENTER);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(self->content), page);

    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *titles = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_hexpand(titles, TRUE);
    self->title = label(NULL, "run-title", 0);
    self->subtitle = label(NULL, "run-subtitle", 0);
    gtk_box_append(GTK_BOX(titles), self->title);
    gtk_box_append(GTK_BOX(titles), self->subtitle);
    gtk_box_append(GTK_BOX(head), titles);
    GtkWidget *stop_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    self->stop_button = gtk_button_new();
    GtkWidget *stop_content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(stop_content), label("❙❙", "run-pause", 0.5));
    self->stop_label = label(_("Arrêter après ce logiciel"), NULL, 0);
    gtk_box_append(GTK_BOX(stop_content), self->stop_label);
    gtk_button_set_child(GTK_BUTTON(self->stop_button), stop_content);
    gtk_widget_add_css_class(self->stop_button, "rv-button");
    gtk_widget_set_halign(self->stop_button, GTK_ALIGN_END);
    g_signal_connect(self->stop_button, "clicked", G_CALLBACK(on_stop_clicked), self);
    self->stop_note = label(NULL, "run-stop-note", 1);
    gtk_box_append(GTK_BOX(stop_box), self->stop_button);
    gtk_box_append(GTK_BOX(stop_box), self->stop_note);
    gtk_box_append(GTK_BOX(head), stop_box);
    gtk_box_append(GTK_BOX(page), head);

    GtkWidget *totals = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(totals, "run-totals");
    self->percent = label(NULL, "run-percent", 0);
    self->count = label(NULL, "run-count", 0);
    gtk_widget_set_valign(self->count, GTK_ALIGN_BASELINE_FILL);
    self->freed_label = label(NULL, "run-freed", 1);
    gtk_widget_set_hexpand(self->freed_label, TRUE);
    gtk_box_append(GTK_BOX(totals), self->percent);
    gtk_box_append(GTK_BOX(totals), self->count);
    gtk_box_append(GTK_BOX(totals), self->freed_label);
    gtk_box_append(GTK_BOX(page), totals);
    self->bar = gtk_progress_bar_new();
    gtk_widget_add_css_class(self->bar, "run-bar");
    gtk_box_append(GTK_BOX(page), self->bar);

    /* Action de fin de lot (F4.10), modifiable pendant l'exécution. */
    GtkWidget *end = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(end, "run-end");
    GtkWidget *end_text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(end_text, TRUE);
    gtk_box_append(GTK_BOX(end_text), label(_("Quand le lot sera terminé"), "run-end-title", 0));
    gtk_box_append(GTK_BOX(end_text),
                   label(_("Kondo peut fermer, mettre en veille, redémarrer ou éteindre l’ordinateur après avoir affiché "
                           "le ticket."),
                         "run-end-sub", 0));
    gtk_box_append(GTK_BOX(end), end_text);
    GtkWidget *select = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(select, "rv-select");
    gtk_widget_set_valign(select, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(select), label(_("À la fin :"), "rv-select-key", 0));
    const char *choices[] = {_("Ne rien faire"), _("Fermer Kondo"), _("Mettre en veille"),
                             _("Redémarrer l’ordinateur"), _("Éteindre l’ordinateur"), NULL};
    self->end_dropdown = gtk_drop_down_new_from_strings(choices);
    g_signal_connect(self->end_dropdown, "notify::selected", G_CALLBACK(on_end_action_changed), self);
    gtk_box_append(GTK_BOX(select), self->end_dropdown);
    gtk_box_append(GTK_BOX(end), select);
    gtk_box_append(GTK_BOX(page), end);

    self->apps_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(self->apps_box, "run-apps");
    gtk_box_append(GTK_BOX(page), self->apps_box);

    /* Volet « Actions en direct ». */
    GtkWidget *live = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(live, "run-live");
    GtkWidget *live_head = gtk_button_new();
    gtk_widget_add_css_class(live_head, "flat");
    gtk_widget_add_css_class(live_head, "run-live-head");
    GtkWidget *lh = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    self->live_chevron = gtk_image_new_from_icon_name("kondo-chevron-down-symbolic");
    gtk_box_append(GTK_BOX(lh), self->live_chevron);
    gtk_box_append(GTK_BOX(lh), label(_("Actions en direct"), "run-live-title", 0));
    gtk_box_append(GTK_BOX(lh), hspacer());
    self->live_count = label(NULL, "run-live-count", 1);
    gtk_box_append(GTK_BOX(lh), self->live_count);
    gtk_button_set_child(GTK_BUTTON(live_head), lh);
    g_signal_connect(live_head, "clicked", G_CALLBACK(on_live_toggle), self);
    gtk_box_append(GTK_BOX(live), live_head);
    self->live_revealer = gtk_revealer_new();
    self->live_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(self->live_list, "run-live-list");
    gtk_revealer_set_child(GTK_REVEALER(self->live_revealer), self->live_list);
    gtk_box_append(GTK_BOX(live), self->live_revealer);
    gtk_box_append(GTK_BOX(page), live);
    g_object_ref_sink(self->content);
}

/* ---------- Ticket de caisse (maquette 05, F7.1) ---------- */

/* Bord dentelé du ticket. */
static void draw_zigzag(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    (void)area;
    (void)data;
    cairo_set_source_rgb(cr, 0.992, 0.992, 0.984);
    const double tooth = 10.0;
    cairo_move_to(cr, 0, 0);
    for (double x = 0; x < width; x += tooth) {
        cairo_line_to(cr, x + tooth / 2, height);
        cairo_line_to(cr, MIN(x + tooth, width), 0);
    }
    cairo_close_path(cr);
    cairo_fill(cr);
}

static GtkWidget *ticket_row(const char *left, const char *right, const char *css)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(row, "tk-row");
    if (css != NULL) {
        gtk_widget_add_css_class(row, css);
    }
    GtkWidget *l = label(left, NULL, 0);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(l, TRUE);
    gtk_box_append(GTK_BOX(row), l);
    if (right != NULL) {
        gtk_box_append(GTK_BOX(row), label(right, NULL, 1));
    }
    return row;
}

static GtkWidget *ticket_rule(void)
{
    GtkWidget *rule = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(rule, "tk-rule");
    return rule;
}

/* Une décimale en Go, comme sur un ticket : « 9,4 ». */
static char *ticket_go(gint64 bytes)
{
    double base = (double)kondo_size_base();
    char *s = g_strdup_printf("%.1f", (double)bytes / (base * base * base));
    for (char *p = s; *p; p++) {
        if (*p == '.') {
            *p = ',';
        }
    }
    return s;
}

static char *ticket_text(KondoRun *self)
{
    GString *s = g_string_new("KONDO · Ticket de nettoyage\n\n");
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        g_autofree char *go = kondo_format_size(a->freed);
        g_string_append_printf(s, "%-40s %10s  %s\n", a->name, go, state_text(a->state));
        if (a->last_error != NULL) {
            g_string_append_printf(s, "  %s\n", a->last_error);
        }
    }
    g_autofree char *total = kondo_format_size(self->freed);
    g_string_append_printf(s, "\nTOTAL LIBÉRÉ %s\nJournal : %s\n", total, self->batch_dir ? self->batch_dir : "—");
    return g_string_free(s, FALSE);
}

static void on_ticket_done(GtkButton *button, KondoRun *self)
{
    (void)button;
    close_modal(self);
    if (g_atomic_int_get(&self->end_action) == KD_END_QUIT) {
        GtkWindow *window = GTK_WINDOW(gtk_widget_get_root(self->content));
        gtk_window_close(window);
        return;
    }
    if (self->finished != NULL) {
        self->finished(self->data);
    }
}

static void on_open_journal(GtkButton *button, KondoRun *self)
{
    if (self->batch_dir == NULL) {
        return;
    }
    g_autoptr(GFile) dir = g_file_new_for_path(self->batch_dir);
    GtkFileLauncher *launcher = gtk_file_launcher_new(dir);
    gtk_file_launcher_launch(launcher, GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button))), NULL, NULL, NULL);
    g_object_unref(launcher);
}

static void on_export_saved(GObject *source, GAsyncResult *result, gpointer data)
{
    KondoRun *self = data;
    g_autoptr(GFile) file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);
    if (file != NULL) {
        g_autofree char *text = ticket_text(self);
        g_file_replace_contents(file, text, strlen(text), NULL, FALSE, G_FILE_CREATE_NONE, NULL, NULL, NULL);
    }
}

static void on_export_ticket(GtkButton *button, KondoRun *self)
{
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_initial_name(dialog, _("Ticket Kondo.txt"));
    gtk_file_dialog_save(dialog, GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button))), NULL, on_export_saved, self);
    g_object_unref(dialog);
}

static void show_ticket(KondoRun *self)
{
    GtkWidget *wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_size_request(wrap, 392, -1);
    GtkWidget *paper = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(paper, "ticket");
    gtk_box_append(GTK_BOX(paper), label("KONDO", "tk-brand", 0.5));
    gtk_box_append(GTK_BOX(paper), label(_("Ticket de nettoyage"), "tk-sub", 0.5));
    g_autoptr(GDateTime) start = g_date_time_new_from_unix_local(self->started_at);
    g_autoptr(GDateTime) end = g_date_time_new_from_unix_local(self->ended_at ? self->ended_at : self->started_at);
    g_autofree char *day = g_date_time_format(start, "%d/%m/%Y");
    g_autofree char *h1 = g_date_time_format(start, "%H:%M");
    g_autofree char *h2 = g_date_time_format(end, "%H:%M");
    gint64 secs = (self->ended_at ? self->ended_at : self->started_at) - self->started_at;
    g_autofree char *when = g_strdup_printf("%s · %s → %s · %d min %02d s", day, h1, h2, (int)(secs / 60),
                                            (int)(secs % 60));
    gtk_box_append(GTK_BOX(paper), label(when, "tk-sub", 0.5));
    gtk_box_append(GTK_BOX(paper), ticket_rule());

    if (self->cancelled) {
        gtk_box_append(GTK_BOX(paper), ticket_row(_("LOT ANNULÉ"), NULL, "tk-strong"));
        GtkWidget *why = label(self->abort_message ? self->abort_message : "", "tk-note", 0);
        gtk_label_set_wrap(GTK_LABEL(why), TRUE);
        gtk_box_append(GTK_BOX(paper), why);
        gtk_box_append(GTK_BOX(paper), ticket_row(_("Rien n’a été supprimé."), NULL, NULL));
    } else {
        gtk_box_append(GTK_BOX(paper), ticket_row(_("ARTICLE"), _("GO LIBÉRÉS"), "tk-head"));
        guint errors = 0;
        for (guint i = 0; i < self->apps->len; i++) {
            RunApp *a = self->apps->pdata[i];
            g_autofree char *go = ticket_go(a->freed);
            const char *mark = a->state == APP_DONE ? " ✓" : (a->state == APP_ERROR ? " ✗" : " –");
            g_autofree char *name = g_strconcat(a->name, mark, NULL);
            gtk_box_append(GTK_BOX(paper), ticket_row(name, go, NULL));
            if (a->kept > 0) {
                g_autofree char *kept = kondo_format_size(a->kept);
                g_autofree char *line = g_strdup_printf(_("  données gardées %s"), kept);
                gtk_box_append(GTK_BOX(paper), ticket_row(line, NULL, "tk-note"));
            }
            if (a->state == APP_ERROR) {
                errors += a->errors;
                g_autofree char *line = g_strdup_printf("  %s", a->last_error ? a->last_error : _("erreur"));
                GtkWidget *r = ticket_row(line, NULL, "tk-note");
                gtk_box_append(GTK_BOX(paper), r);
            } else if (a->state == APP_SKIPPED) {
                gtk_box_append(GTK_BOX(paper), ticket_row(_("  non touché (lot arrêté)"), NULL, "tk-note"));
            }
        }
        gtk_box_append(GTK_BOX(paper), ticket_rule());
        g_autofree char *err = errors ? g_strdup_printf("%u", errors) : g_strdup(_("aucune"));
        gtk_box_append(GTK_BOX(paper), ticket_row(_("Erreurs"), err, NULL));
        g_autofree char *saved = g_strdup_printf("%u", self->backups);
        gtk_box_append(GTK_BOX(paper),
                       ticket_row(on_mac() ? _("Éléments sauvegardés") : _("Clés de registre sauv."), saved, NULL));
        gtk_box_append(GTK_BOX(paper), ticket_rule());
        g_autofree char *total = kondo_format_size(self->freed);
        gtk_box_append(GTK_BOX(paper), ticket_row(_("TOTAL LIBÉRÉ"), total, "tk-total"));
    }
    gtk_box_append(GTK_BOX(paper), ticket_rule());
    g_autofree char *iso = g_date_time_format(start, "%Y-%m-%d");
    g_autofree char *journal = g_strdup_printf(_("Journal n° %s-%03lld"), iso, (long long)self->batch_id);
    gtk_box_append(GTK_BOX(paper), label(journal, "tk-sub", 0.5));
    gtk_box_append(GTK_BOX(wrap), paper);
    GtkWidget *zigzag = gtk_drawing_area_new();
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(zigzag), 6);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(zigzag), draw_zigzag, NULL, NULL);
    gtk_widget_set_margin_top(zigzag, -16);
    gtk_box_append(GTK_BOX(wrap), zigzag);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(buttons, GTK_ALIGN_CENTER);
    GtkWidget *journal_btn = gtk_button_new_with_label(_("Voir le journal technique"));
    gtk_widget_add_css_class(journal_btn, "rv-button");
    gtk_widget_set_sensitive(journal_btn, self->batch_dir != NULL);
    g_signal_connect(journal_btn, "clicked", G_CALLBACK(on_open_journal), self);
    GtkWidget *export = gtk_button_new_with_label(_("Exporter"));
    gtk_widget_add_css_class(export, "rv-button");
    g_signal_connect(export, "clicked", G_CALLBACK(on_export_ticket), self);
    GtkWidget *done = gtk_button_new_with_label(_("Terminé"));
    gtk_widget_add_css_class(done, "primary");
    g_signal_connect(done, "clicked", G_CALLBACK(on_ticket_done), self);
    gtk_box_append(GTK_BOX(buttons), journal_btn);
    gtk_box_append(GTK_BOX(buttons), export);
    gtk_box_append(GTK_BOX(buttons), done);
    gtk_box_append(GTK_BOX(wrap), buttons);
    open_modal(self, wrap);
    gtk_widget_grab_focus(done);
}

/* ---------- Cycle de vie ---------- */

KondoRun *kondo_run_new(KondoRunFn started, KondoRunFn finished, gpointer data, GtkOverlay *overlay,
                        GtkWidget *background)
{
    KondoRun *self = g_new0(KondoRun, 1);
    self->started = started;
    self->finished = finished;
    self->data = data;
    self->overlay = overlay;
    self->background = background;
    self->items = g_ptr_array_new_with_free_func(g_object_unref);
    self->apps = g_ptr_array_new_with_free_func(run_app_free);
    g_mutex_init(&self->lock);
    g_cond_init(&self->cond);
    build_progress(self);
    return self;
}

void kondo_run_free(KondoRun *self)
{
    if (self == NULL) {
        return;
    }
    stop_approval_timer(self);
    kd_plan_free(self->plan);
    g_free(self->skip);
    g_ptr_array_unref(self->apps);
    g_ptr_array_unref(self->items);
    if (self->mismatch_checks != NULL) {
        g_ptr_array_unref(self->mismatch_checks);
    }
    g_free(self->batch_dir);
    g_free(self->abort_message);
    g_object_unref(self->content);
    g_mutex_clear(&self->lock);
    g_cond_clear(&self->cond);
    g_free(self);
}

GtkWidget *kondo_run_get_content(KondoRun *self)
{
    return self->content;
}

gboolean kondo_run_is_busy(KondoRun *self)
{
    return self->busy;
}

/* ---------- Démonstration pour les captures (aucune opération exécutée) ---------- */

void kondo_run_demo(KondoRun *self, GPtrArray *items, gboolean ticket)
{
    g_ptr_array_set_size(self->apps, 0);
    for (guint i = 0; i < items->len; i++) {
        KondoItem *item = items->pdata[i];
        RunApp *a = g_new0(RunApp, 1);
        a->item = g_object_ref(item);
        a->index = kondo_item_get_index(item);
        a->name = g_strdup(kondo_item_get_app(item)->name);
        a->planned = MAX(kondo_item_get_size(item), 0);
        g_ptr_array_add(self->apps, a);
    }
    self->busy = TRUE;
    self->planned = 0;
    for (guint i = 0; i < self->apps->len; i++) {
        self->planned += ((RunApp *)self->apps->pdata[i])->planned;
    }
    self->started_at = g_get_real_time() / G_USEC_PER_SEC - 312;
    show_progress(self);
    for (guint i = 0; i < self->apps->len; i++) {
        RunApp *a = self->apps->pdata[i];
        if (i == 0) {
            a->state = APP_DONE;
            a->freed = a->planned;
        } else if (i == 1) {
            a->state = APP_RUNNING;
            a->freed = a->planned * 6 / 10;
        }
        self->freed += a->freed;
        update_app_row(a);
        g_autofree char *where = g_strdup_printf("~/Library/Caches/%s", a->name);
        add_live_line(self, _("Supprimé"), where, FALSE);
    }
    update_totals(self);
    if (ticket) {
        for (guint i = 0; i < self->apps->len; i++) {
            RunApp *a = self->apps->pdata[i];
            a->state = APP_DONE;
            self->freed += a->planned - a->freed;
            a->freed = a->planned;
        }
        self->busy = FALSE;
        self->ended_at = g_get_real_time() / G_USEC_PER_SEC;
        self->batch_id = 1;
        update_totals(self);
        show_ticket(self);
    }
}
