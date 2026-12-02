// SPDX-License-Identifier: GPL-3.0-only
// Écran de simulation (maquette 07) : le plan du lot, tel que la suppression
// l'exécuterait, sans rien modifier (F6.1, F6.2).
#include "kondo-simulation.h"

#include <glib/gi18n.h>

#include "format.h"

enum {
    TECH_PREVIEW = 8, /* opérations visibles avant « Tout afficher » */
};

struct _KondoSimulation {
    GtkWidget *content;
    GtkWidget *results;    /* colonne de gauche, reconstruite */
    GtkWidget *summary;    /* colonne de droite, reconstruite */
    GtkWidget *header_start;
    kd_plan *plan;
    GPtrArray *items;      /* KondoItem* possédés */
    GHashTable *expanded;  /* index d'app → vue technique dépliée */
    GHashTable *show_all;  /* index d'app → toutes les opérations affichées */
    KondoSimulationFn back;
    KondoSimulationFn uninstall;
    gpointer data;
};

static void rebuild(KondoSimulation *self);

/* ---------- Textes ---------- */

static KondoItem *item_for_app(KondoSimulation *self, size_t app)
{
    for (guint i = 0; i < self->items->len; i++) {
        if (kondo_item_get_index(self->items->pdata[i]) == app) {
            return self->items->pdata[i];
        }
    }
    return NULL;
}

static const char *op_code(const kd_op *op)
{
    switch (op->kind) {
    case KD_OP_QUIT_APP:
        return "QUIT";
    case KD_OP_RUN_UNINSTALLER:
        return "RUN";
    case KD_OP_DELETE_PATH:
        return "DEL";
    case KD_OP_DELETE_REGKEY:
        return "REG SAVE+DEL";
    case KD_OP_DELETE_SERVICE:
        return "STOP+DEL";
    case KD_OP_DELETE_TASK:
        return "DEL TASK";
    case KD_OP_DELETE_LAUNCHD:
        return "STOP+SAVE+DEL";
    case KD_OP_REMOVE_DOCK:
        return "DOCK";
    case KD_OP_FORGET_RECEIPT:
        return "FORGET";
    }
    return "?";
}

/* Exécutable d'une commande de désinstallation, pour l'affichage. */
static char *command_name(const char *cmd)
{
    const char *start = cmd;
    const char *end = NULL;
    if (*start == '"') {
        start++;
        end = strchr(start, '"');
    } else {
        const char *exe = g_strrstr(start, ".exe");
        const char *EXE = g_strrstr(start, ".EXE");
        end = exe ? exe + 4 : (EXE ? EXE + 4 : NULL);
    }
    g_autofree char *path = end ? g_strndup(start, (gsize)(end - start)) : g_strdup(start);
    for (char *p = path; *p; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    return g_path_get_basename(path);
}

static char *op_text(const kd_op *op)
{
    switch (op->kind) {
    case KD_OP_QUIT_APP:
        return g_strdup(_("fermer l’app si elle est ouverte"));
    case KD_OP_RUN_UNINSTALLER: {
        g_autofree char *exe = command_name(op->target);
        if (op->trust == KD_TRUST_SIGNED && op->detail != NULL) {
            return g_strdup_printf(_("%s (signé %s)"), exe, op->detail);
        }
        if (op->trust == KD_TRUST_MISMATCH && op->detail != NULL) {
            return g_strdup_printf(_("%s (signé %s, éditeur différent)"), exe, op->detail);
        }
        return g_strdup_printf(_("%s (non signé)"), exe);
    }
    case KD_OP_DELETE_REGKEY:
        return g_strdup_printf(_("%s → journal (.reg)"), op->target);
    case KD_OP_DELETE_SERVICE:
        return g_strdup_printf(_("service « %s »"), op->target);
    case KD_OP_DELETE_TASK:
        return g_strdup_printf(_("tâche « %s »"), op->target);
    case KD_OP_REMOVE_DOCK:
        return g_strdup(_("icône du Dock (préférences du Dock sauvegardées)"));
    case KD_OP_FORGET_RECEIPT: {
        g_autofree char *base = g_path_get_basename(op->target);
        return g_strdup_printf(_("reçu d’installation %s"), base);
    }
    default:
        return kondo_shorten_path(op->target);
    }
}

/* ---------- Calculs par logiciel ---------- */

typedef struct {
    gint64 freed;
    gint64 files;
    guint regkeys, services, tasks, launchd, shortcuts, admin, ops;
    gint64 kept;
    const kd_op *uninstaller;
} AppFacts;

static AppFacts facts_for(KondoSimulation *self, size_t app)
{
    AppFacts f = {0};
    for (size_t i = 0; i < self->plan->count; i++) {
        const kd_op *op = &self->plan->ops[i];
        if (op->app != app) {
            continue;
        }
        f.ops++;
        f.admin += op->needs_admin ? 1 : 0;
        if (op->size > 0) {
            f.freed += op->size;
        }
        switch (op->kind) {
        case KD_OP_DELETE_PATH:
            f.files += op->files > 0 ? op->files : 1;
            break;
        case KD_OP_DELETE_REGKEY:
            f.regkeys++;
            break;
        case KD_OP_DELETE_SERVICE:
            f.services++;
            break;
        case KD_OP_DELETE_TASK:
            f.tasks++;
            break;
        case KD_OP_DELETE_LAUNCHD:
            f.launchd++;
            break;
        case KD_OP_REMOVE_DOCK:
            f.shortcuts++;
            break;
        case KD_OP_RUN_UNINSTALLER:
            f.uninstaller = op;
            break;
        default:
            break;
        }
    }
    KondoItem *item = item_for_app(self, app);
    const kd_leftovers *l = item ? kondo_item_get_leftovers(item) : NULL;
    for (size_t i = 0; l != NULL && i < l->count; i++) {
        if (l->items[i].personal && !kondo_item_get_checked(item, (guint)i) && l->items[i].size > 0) {
            f.kept += l->items[i].size;
        }
    }
    return f;
}

/* « 1 862 fichiers, 4 clés de registre et 1 service » */
static char *deletion_summary(const AppFacts *f)
{
    g_autoptr(GPtrArray) parts = g_ptr_array_new_with_free_func(g_free);
    if (f->files > 0) {
        g_autofree char *n = kondo_format_count(f->files);
        g_ptr_array_add(parts, g_strdup_printf(g_dngettext(NULL, "%s fichier", "%s fichiers", (gulong)f->files), n));
    }
    if (f->regkeys > 0) {
        g_ptr_array_add(parts, g_strdup_printf(g_dngettext(NULL, "%u clé de registre", "%u clés de registre", f->regkeys),
                                               f->regkeys));
    }
    if (f->services > 0) {
        g_ptr_array_add(parts, g_strdup_printf(g_dngettext(NULL, "%u service", "%u services", f->services), f->services));
    }
    if (f->tasks > 0) {
        g_ptr_array_add(parts,
                        g_strdup_printf(g_dngettext(NULL, "%u tâche planifiée", "%u tâches planifiées", f->tasks), f->tasks));
    }
    if (f->launchd > 0) {
        g_ptr_array_add(parts, g_strdup_printf(g_dngettext(NULL, "%u lancement automatique", "%u lancements automatiques",
                                                           f->launchd),
                                               f->launchd));
    }
    if (f->shortcuts > 0) {
        g_ptr_array_add(parts, g_strdup(_("l’icône du Dock")));
    }
    if (parts->len == 0) {
        return g_strdup(_("Aucun élément à supprimer."));
    }
    GString *s = g_string_new(_("Supprime "));
    for (guint i = 0; i < parts->len; i++) {
        if (i > 0) {
            g_string_append(s, i + 1 == parts->len ? _(" et ") : ", ");
        }
        g_string_append(s, parts->pdata[i]);
    }
    g_string_append(s, ".");
    return g_string_free(s, FALSE);
}

/* ---------- Construction ---------- */

static GtkWidget *fact(const char *icon, const char *css, const char *text, const char *muted)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(row, "sim-fact");
    if (css != NULL) {
        gtk_widget_add_css_class(row, css);
    }
    GtkWidget *image = gtk_image_new_from_icon_name(icon);
    gtk_widget_set_valign(image, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(row), image);
    g_autofree char *markup = muted ? g_markup_printf_escaped("%s <span foreground=\"#737373\">%s</span>", text, muted)
                                    : g_markup_escape_text(text, -1);
    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(label), markup);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_box_append(GTK_BOX(row), label);
    return row;
}

static void on_toggle_tech(GtkButton *button, KondoSimulation *self)
{
    gpointer key = g_object_get_data(G_OBJECT(button), "app");
    if (g_hash_table_contains(self->expanded, key)) {
        g_hash_table_remove(self->expanded, key);
    } else {
        g_hash_table_add(self->expanded, key);
    }
    rebuild(self);
}

static void on_show_all(GtkButton *button, KondoSimulation *self)
{
    g_hash_table_add(self->show_all, g_object_get_data(G_OBJECT(button), "app"));
    rebuild(self);
}

static GtkWidget *app_card(KondoSimulation *self, size_t app)
{
    KondoItem *item = item_for_app(self, app);
    const kd_app *a = &kondo_item_get_inventory(item)->apps[app];
    AppFacts f = facts_for(self, app);

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(card, "sim-app");
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(head, "sim-app-head");
    GtkWidget *name = gtk_label_new(a->name);
    gtk_widget_add_css_class(name, "sim-app-name");
    gtk_box_append(GTK_BOX(head), name);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(head), spacer);
    g_autofree char *size = kondo_format_size(f.freed);
    GtkWidget *size_label = gtk_label_new(size);
    gtk_widget_add_css_class(size_label, "sim-app-size");
    gtk_box_append(GTK_BOX(head), size_label);
    gtk_box_append(GTK_BOX(card), head);

    GtkWidget *facts = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(facts, "sim-facts");
    if (f.kept > 0) {
        g_autofree char *kept = kondo_format_size(f.kept);
        g_autofree char *text = g_strdup_printf(_("Tes données personnelles sont gardées (%s), selon ton réglage."), kept);
        gtk_box_append(GTK_BOX(facts), fact("kondo-package-symbolic", NULL, text, NULL));
    }
    if (f.uninstaller != NULL) {
        g_autofree char *exe = command_name(f.uninstaller->target);
        g_autofree char *text = NULL;
        const char *css = "warn";
        if (f.uninstaller->trust == KD_TRUST_SIGNED) {
            text = g_strdup_printf(_("Lance %s, signé %s."), exe, f.uninstaller->detail);
        } else if (f.uninstaller->trust == KD_TRUST_MISMATCH) {
            text = g_strdup_printf(_("Lance %s, signé par %s et non par l’éditeur affiché : Kondo te demandera de "
                                     "confirmer."),
                                   exe, f.uninstaller->detail ? f.uninstaller->detail : "?");
            css = "bad";
        } else {
            text = g_strdup_printf(_("Lance %s, éditeur non vérifié : Kondo demandera les droits séparément."), exe);
        }
        gtk_box_append(GTK_BOX(facts), fact("kondo-triangle-alert-symbolic", css, text,
                                            _("Il peut faire des actions que cette simulation ne voit pas.")));
    }
    g_autofree char *summary = deletion_summary(&f);
    g_autofree char *admin = f.admin > 0 ? g_strdup_printf(g_dngettext(NULL, "%u opération demande les droits administrateur.",
                                                                       "%u opérations demandent les droits administrateur.",
                                                                       f.admin),
                                                           f.admin)
                                         : NULL;
    gtk_box_append(GTK_BOX(facts), fact("kondo-trash-2-symbolic", NULL, summary, admin));
    gtk_box_append(GTK_BOX(card), facts);

    /* Vue technique (F6.2). */
    gpointer key = GSIZE_TO_POINTER(app + 1);
    gboolean open = g_hash_table_contains(self->expanded, key);
    GtkWidget *tech = gtk_button_new();
    gtk_widget_add_css_class(tech, "flat");
    gtk_widget_add_css_class(tech, "sim-tech");
    GtkWidget *tech_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(tech_box), gtk_image_new_from_icon_name(open ? "kondo-chevron-down-symbolic"
                                                                        : "kondo-chevron-right-symbolic"));
    gtk_box_append(GTK_BOX(tech_box), gtk_label_new(_("Vue technique")));
    GtkWidget *tspacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(tspacer, TRUE);
    gtk_box_append(GTK_BOX(tech_box), tspacer);
    g_autofree char *count = g_strdup_printf(g_dngettext(NULL, "%u opération", "%u opérations", f.ops), f.ops);
    GtkWidget *count_label = gtk_label_new(count);
    gtk_widget_add_css_class(count_label, "sim-count");
    gtk_box_append(GTK_BOX(tech_box), count_label);
    gtk_button_set_child(GTK_BUTTON(tech), tech_box);
    g_object_set_data(G_OBJECT(tech), "app", key);
    g_signal_connect(tech, "clicked", G_CALLBACK(on_toggle_tech), self);
    gtk_box_append(GTK_BOX(card), tech);

    if (open) {
        GtkWidget *log = gtk_grid_new();
        gtk_widget_add_css_class(log, "sim-log");
        gtk_grid_set_column_spacing(GTK_GRID(log), 12);
        gboolean all = g_hash_table_contains(self->show_all, key);
        int row = 0;
        guint hidden = 0;
        for (size_t i = 0; i < self->plan->count; i++) {
            const kd_op *op = &self->plan->ops[i];
            if (op->app != app) {
                continue;
            }
            if (!all && row >= TECH_PREVIEW) {
                hidden++;
                continue;
            }
            GtkWidget *code = gtk_label_new(op_code(op));
            gtk_label_set_xalign(GTK_LABEL(code), 0);
            gtk_widget_add_css_class(code, "sim-op");
            g_autofree char *text = op_text(op);
            g_autofree char *line = op->needs_admin ? g_strdup_printf(_("%s · administrateur"), text) : g_strdup(text);
            GtkWidget *target = gtk_label_new(line);
            gtk_label_set_xalign(GTK_LABEL(target), 0);
            gtk_label_set_ellipsize(GTK_LABEL(target), PANGO_ELLIPSIZE_MIDDLE);
            gtk_label_set_selectable(GTK_LABEL(target), TRUE);
            gtk_widget_set_hexpand(target, TRUE);
            gtk_widget_set_tooltip_text(target, op->target);
            if (op->needs_admin) {
                gtk_widget_add_css_class(code, "risk");
                gtk_widget_add_css_class(target, "risk");
            }
            gtk_grid_attach(GTK_GRID(log), code, 0, row, 1, 1);
            gtk_grid_attach(GTK_GRID(log), target, 1, row, 1, 1);
            row++;
        }
        if (hidden > 0) {
            GtkWidget *more = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
            g_autofree char *text = g_strdup_printf(g_dngettext(NULL, "+ %u autre opération ·", "+ %u autres opérations ·",
                                                                hidden),
                                                    hidden);
            GtkWidget *label = gtk_label_new(text);
            gtk_widget_add_css_class(label, "sim-more");
            gtk_box_append(GTK_BOX(more), label);
            GtkWidget *link = gtk_button_new_with_label(_("Tout afficher"));
            gtk_widget_add_css_class(link, "flat");
            gtk_widget_add_css_class(link, "rv-link");
            g_object_set_data(G_OBJECT(link), "app", key);
            g_signal_connect(link, "clicked", G_CALLBACK(on_show_all), self);
            gtk_box_append(GTK_BOX(more), link);
            gtk_grid_attach(GTK_GRID(log), more, 0, row, 2, 1);
        }
        gtk_box_append(GTK_BOX(card), log);
    }
    return card;
}

static void on_uninstall(GtkButton *button, KondoSimulation *self)
{
    (void)button;
    if (self->uninstall != NULL) {
        self->uninstall(self->data);
    }
}

static void on_export_saved(GObject *source, GAsyncResult *result, gpointer data)
{
    KondoSimulation *self = data;
    g_autoptr(GFile) file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);
    if (file == NULL) {
        return;
    }
    g_autofree char *report = kondo_simulation_report(self);
    g_autoptr(GError) error = NULL;
    if (!g_file_replace_contents(file, report, strlen(report), NULL, FALSE, G_FILE_CREATE_NONE, NULL, NULL, &error)) {
        g_warning("Export impossible : %s", error->message);
    }
}

static void on_export(GtkButton *button, KondoSimulation *self)
{
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Exporter le rapport de simulation"));
    gtk_file_dialog_set_initial_name(dialog, _("Simulation Kondo.txt"));
    gtk_file_dialog_save(dialog, GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button))), NULL, on_export_saved, self);
    g_object_unref(dialog);
}

static void build_summary(KondoSimulation *self)
{
    GtkWidget *box = self->summary;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(box)) != NULL) {
        gtk_box_remove(GTK_BOX(box), child);
    }
    gint64 total = 0;
    gboolean admin = FALSE, backups = FALSE;
    for (size_t i = 0; i < self->plan->count; i++) {
        const kd_op *op = &self->plan->ops[i];
        total += op->size > 0 ? op->size : 0;
        admin |= op->needs_admin;
        backups |= op->kind == KD_OP_DELETE_REGKEY || op->kind == KD_OP_DELETE_LAUNCHD || op->kind == KD_OP_REMOVE_DOCK;
    }

    GtkWidget *label = gtk_label_new(_("Espace qui serait libéré"));
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_widget_add_css_class(label, "sim-s-label");
    gtk_box_append(GTK_BOX(box), label);
    g_autofree char *big = kondo_format_size(total);
    GtkWidget *big_label = gtk_label_new(big);
    gtk_label_set_xalign(GTK_LABEL(big_label), 0);
    gtk_widget_add_css_class(big_label, "sim-s-big");
    gtk_box_append(GTK_BOX(box), big_label);

    /* Barre de répartition et légende, un logiciel par segment. */
    GtkWidget *split = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(split, "sim-split");
    gtk_box_set_homogeneous(GTK_BOX(split), FALSE);
    GtkWidget *legend = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(legend, "sim-legend");
    for (guint i = 0; i < self->items->len; i++) {
        KondoItem *item = self->items->pdata[i];
        AppFacts f = facts_for(self, kondo_item_get_index(item));
        if (total > 0 && f.freed > 0) {
            GtkWidget *seg = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
            gtk_widget_add_css_class(seg, "sim-seg");
            gtk_widget_add_css_class(seg, i == 0 ? "s0" : (i == 1 ? "s1" : "s2"));
            int width = (int)(336.0 * (double)f.freed / (double)total);
            gtk_widget_set_size_request(seg, MAX(width, 2), 8);
            gtk_box_append(GTK_BOX(split), seg);
        }
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        GtkWidget *name = gtk_label_new(kondo_item_get_app(item)->name);
        gtk_label_set_xalign(GTK_LABEL(name), 0);
        gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(name, TRUE);
        gtk_widget_add_css_class(name, "dim");
        g_autofree char *size = kondo_format_size(f.freed);
        GtkWidget *size_label = gtk_label_new(size);
        gtk_widget_add_css_class(size_label, "sim-legend-size");
        gtk_box_append(GTK_BOX(row), name);
        gtk_box_append(GTK_BOX(row), size_label);
        gtk_box_append(GTK_BOX(legend), row);
    }
    gtk_box_append(GTK_BOX(box), split);
    gtk_box_append(GTK_BOX(box), legend);

    GtkWidget *h4 = gtk_label_new(_("Ce qui se passera ensuite"));
    gtk_label_set_xalign(GTK_LABEL(h4), 0);
    gtk_widget_add_css_class(h4, "sim-h4");
    gtk_box_append(GTK_BOX(box), h4);
    g_autoptr(GPtrArray) steps = g_ptr_array_new_with_free_func(g_free);
    if (admin) {
#ifdef __APPLE__
        g_ptr_array_add(steps, g_strdup(_("macOS demande Touch ID ou ton mot de passe, une fois pour le lot")));
#else
        g_ptr_array_add(steps, g_strdup(_("Windows demande les droits administrateur, une fois pour le lot")));
#endif
    }
    if (backups) {
#ifdef __APPLE__
        g_ptr_array_add(steps, g_strdup(_("Les préférences et services supprimés sont sauvegardés dans le journal")));
#else
        g_ptr_array_add(steps, g_strdup(_("Le registre est sauvegardé dans le journal pour pouvoir le restaurer")));
#endif
    }
    guint n = self->items->len;
    g_ptr_array_add(steps, g_strdup_printf(g_dngettext(NULL, "Le logiciel est supprimé", "Les %u logiciels sont supprimés, "
                                                                                          "un par un",
                                                       n),
                                           n));
    g_ptr_array_add(steps, g_strdup(_("Le ticket de caisse résume ce qui a été fait")));
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(list, "sim-steps");
    for (guint i = 0; i < steps->len; i++) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        g_autofree char *num = g_strdup_printf("%u", i + 1);
        GtkWidget *bullet = gtk_label_new(num);
        gtk_widget_add_css_class(bullet, "sim-step-num");
        gtk_widget_set_valign(bullet, GTK_ALIGN_START);
        GtkWidget *text = gtk_label_new(steps->pdata[i]);
        gtk_label_set_xalign(GTK_LABEL(text), 0);
        gtk_label_set_wrap(GTK_LABEL(text), TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(text), 36); /* la colonne fait 400 px */
        gtk_widget_set_hexpand(text, TRUE);
        gtk_box_append(GTK_BOX(row), bullet);
        gtk_box_append(GTK_BOX(row), text);
        gtk_box_append(GTK_BOX(list), row);
    }
    gtk_box_append(GTK_BOX(box), list);

    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_vexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(box), spacer);
    g_autofree char *action =
        g_strdup_printf(g_dngettext(NULL, "Désinstaller %u logiciel", "Désinstaller %u logiciels", n), n);
    GtkWidget *go = gtk_button_new_with_label(action);
    gtk_widget_add_css_class(go, "primary");
    g_signal_connect(go, "clicked", G_CALLBACK(on_uninstall), self);
    gtk_box_append(GTK_BOX(box), go);
    GtkWidget *export = gtk_button_new();
    GtkWidget *export_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(export_box, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(export_box), gtk_image_new_from_icon_name("kondo-arrow-down-symbolic"));
    gtk_box_append(GTK_BOX(export_box), gtk_label_new(_("Exporter le rapport")));
    gtk_button_set_child(GTK_BUTTON(export), export_box);
    gtk_widget_add_css_class(export, "rv-button");
    gtk_widget_add_css_class(export, "sim-export");
    g_signal_connect(export, "clicked", G_CALLBACK(on_export), self);
    gtk_box_append(GTK_BOX(box), export);
}

static void rebuild(KondoSimulation *self)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(self->results)) != NULL) {
        gtk_box_remove(GTK_BOX(self->results), child);
    }
    GtkWidget *h2 = gtk_label_new(_("Ce que Kondo ferait pour chaque logiciel"));
    gtk_label_set_xalign(GTK_LABEL(h2), 0);
    gtk_widget_add_css_class(h2, "sim-h2");
    gtk_box_append(GTK_BOX(self->results), h2);
    guint n = self->items->len;
    g_autofree char *apps = g_strdup_printf(g_dngettext(NULL, "%u logiciel", "%u logiciels", n), n);
    g_autofree char *lead = g_strdup_printf(_("%s · %zu opérations simulées"), apps, self->plan->count);
    GtkWidget *lead_label = gtk_label_new(lead);
    gtk_label_set_xalign(GTK_LABEL(lead_label), 0);
    gtk_widget_add_css_class(lead_label, "sim-lead");
    gtk_box_append(GTK_BOX(self->results), lead_label);
    for (guint i = 0; i < n; i++) {
        gtk_box_append(GTK_BOX(self->results), app_card(self, kondo_item_get_index(self->items->pdata[i])));
    }
    build_summary(self);
}

/* ---------- Cycle de vie ---------- */

static void on_back(GtkButton *button, KondoSimulation *self)
{
    (void)button;
    if (self->back != NULL) {
        self->back(self->data);
    }
}

KondoSimulation *kondo_simulation_new(KondoSimulationFn back, KondoSimulationFn uninstall, gpointer data)
{
    KondoSimulation *self = g_new0(KondoSimulation, 1);
    self->back = back;
    self->uninstall = uninstall;
    self->data = data;
    self->items = g_ptr_array_new_with_free_func(g_object_unref);
    self->expanded = g_hash_table_new(g_direct_hash, g_direct_equal);
    self->show_all = g_hash_table_new(g_direct_hash, g_direct_equal);

    self->content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(self->content, "simulation");
    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_hexpand(scroller, TRUE);
    self->results = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(self->results, "sim-results");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), self->results);
    gtk_box_append(GTK_BOX(self->content), scroller);
    self->summary = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(self->summary, 400, -1);
    gtk_widget_set_hexpand(self->summary, FALSE); /* colonne fixe, comme la maquette */
    gtk_widget_add_css_class(self->summary, "sim-summary");
    gtk_box_append(GTK_BOX(self->content), self->summary);

    self->header_start = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *back_btn = gtk_button_new();
    GtkWidget *back_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(back_box), gtk_image_new_from_icon_name("kondo-arrow-left-symbolic"));
    gtk_box_append(GTK_BOX(back_box), gtk_label_new(_("Corbeille")));
    gtk_button_set_child(GTK_BUTTON(back_btn), back_box);
    gtk_widget_add_css_class(back_btn, "flat");
    gtk_widget_add_css_class(back_btn, "rv-back_btn");
    gtk_widget_set_tooltip_text(back_btn, _("Revenir à la corbeille (Échap)"));
    g_signal_connect(back_btn, "clicked", G_CALLBACK(on_back), self);
    gtk_box_append(GTK_BOX(self->header_start), back_btn);
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_VERTICAL);
    gtk_widget_add_css_class(sep, "sim-sep");
    gtk_box_append(GTK_BOX(self->header_start), sep);
    GtkWidget *title = gtk_label_new(_("Simulation de la désinstallation"));
    gtk_widget_add_css_class(title, "sim-title");
    gtk_box_append(GTK_BOX(self->header_start), title);
    GtkWidget *pill = gtk_label_new(_("Aperçu · rien n’a encore été modifié"));
    gtk_widget_add_css_class(pill, "sim-pill");
    gtk_widget_set_valign(pill, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(self->header_start), pill);

    g_object_ref_sink(self->content);
    g_object_ref_sink(self->header_start);
    return self;
}

void kondo_simulation_free(KondoSimulation *self)
{
    if (self == NULL) {
        return;
    }
    kd_plan_free(self->plan);
    g_ptr_array_unref(self->items);
    g_hash_table_unref(self->expanded);
    g_hash_table_unref(self->show_all);
    g_object_unref(self->content);
    g_object_unref(self->header_start);
    g_free(self);
}

GtkWidget *kondo_simulation_get_content(KondoSimulation *self)
{
    return self->content;
}

GtkWidget *kondo_simulation_get_header_start(KondoSimulation *self)
{
    return self->header_start;
}

void kondo_simulation_set_plan(KondoSimulation *self, kd_plan *plan, GPtrArray *items)
{
    kd_plan_free(self->plan);
    self->plan = plan;
    g_ptr_array_set_size(self->items, 0);
    for (guint i = 0; i < items->len; i++) {
        g_ptr_array_add(self->items, g_object_ref(items->pdata[i]));
    }
    g_hash_table_remove_all(self->expanded);
    g_hash_table_remove_all(self->show_all);
    rebuild(self);
}

char *kondo_simulation_report(KondoSimulation *self)
{
    GString *s = g_string_new(_("Simulation de la désinstallation · rien n’a été modifié\n\n"));
    for (guint i = 0; self->plan != NULL && i < self->items->len; i++) {
        size_t app = kondo_item_get_index(self->items->pdata[i]);
        g_string_append_printf(s, "%s\n", kondo_item_get_app(self->items->pdata[i])->name);
        for (size_t j = 0; j < self->plan->count; j++) {
            const kd_op *op = &self->plan->ops[j];
            if (op->app == app) {
                g_autofree char *text = op_text(op);
                g_string_append_printf(s, "  %-14s %s%s\n", op_code(op), op->kind == KD_OP_DELETE_PATH ? op->target : text,
                                       op->needs_admin ? _(" (administrateur)") : "");
            }
        }
        g_string_append_c(s, '\n');
    }
    return g_string_free(s, FALSE);
}
