// SPDX-License-Identifier: GPL-3.0-only
// Écran des paramètres (maquette 08, F8.5) : une colonne de sections, un
// sommaire à gauche qui suit le défilement. Chaque réglage est enregistré dès
// qu'il change.
#include "kondo-settings.h"

#include <glib/gi18n.h>
#include <stdlib.h>
#include <string.h>

#include "format.h"
#include "kondo-item.h"
#include "prefs.h"

struct _KondoSettings {
    kd_db *db;
    GListModel *apps;
    GtkWidget *content;
    GtkWidget *header_start;
    GtkWidget *scroller;
    GtkWidget *nav;
    GtkWidget *column;
    GtkWidget *grid;
    GPtrArray *sections;  /* GtkWidget*, dans l'ordre du sommaire */
    GPtrArray *dropdowns; /* GtkDropDown* liés à un réglage */
    GtkWidget *system_switch;
    GtkWidget *exceptions_list;
    GtkWidget *folders_list;
    GtkWidget *apps_list;
    GtkWidget *service_label;
    GtkWidget *service_button;
    KondoSettingsFn back;
    KondoSettingsFn changed;
    KondoSettingsFn rescue;
    gpointer data;
    gboolean syncing;
};

static void rebuild_lists(KondoSettings *self);

static gboolean on_mac(void)
{
#ifdef __APPLE__
    return TRUE;
#else
    return FALSE;
#endif
}

static void notify_changed(KondoSettings *self)
{
    if (self->changed != NULL) {
        self->changed(self->data);
    }
}

static GtkWidget *label(const char *text, const char *css_class, float xalign)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    /* Largeur naturelle réduite : la colonne garde ses 720 px et le texte se
     * replie sur la place qu'elle lui donne. */
    gtk_label_set_max_width_chars(GTK_LABEL(l), 40);
    if (css_class != NULL) {
        gtk_widget_add_css_class(l, css_class);
    }
    return l;
}

static GtkWidget *icon_button(const char *icon, const char *text)
{
    GtkWidget *button = gtk_button_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    if (icon != NULL) {
        gtk_box_append(GTK_BOX(box), gtk_image_new_from_icon_name(icon));
    }
    gtk_box_append(GTK_BOX(box), gtk_label_new(text));
    gtk_button_set_child(GTK_BUTTON(button), box);
    gtk_widget_add_css_class(button, "st-button");
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    return button;
}

/* ---------- Structure : sections et lignes ---------- */

static GtkWidget *section(KondoSettings *self, const char *title, const char *intro)
{
    GtkWidget *sec = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(sec, "st-section");
    gtk_box_append(GTK_BOX(sec), label(title, "st-h2", 0));
    if (intro != NULL) {
        gtk_box_append(GTK_BOX(sec), label(intro, "st-intro", 0));
    }
    gtk_box_append(GTK_BOX(self->column), sec);
    g_ptr_array_add(self->sections, sec);

    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *text = label(title, NULL, 0);
    gtk_label_set_wrap(GTK_LABEL(text), FALSE);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), text);
    gtk_list_box_append(GTK_LIST_BOX(self->nav), row);
    return sec;
}

/* Libellé en gras, explication éventuelle en dessous, contrôle à droite. */
static GtkWidget *row(GtkWidget *sec, const char *title, const char *hint, GtkWidget *control)
{
    GtkWidget *r = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 32);
    gtk_widget_add_css_class(r, "st-row");
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(text, TRUE);
    gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(text), label(title, "st-label", 0));
    if (hint != NULL) {
        gtk_box_append(GTK_BOX(text), label(hint, "st-hint", 0));
    }
    gtk_box_append(GTK_BOX(r), text);
    if (control != NULL) {
        gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
        gtk_box_append(GTK_BOX(r), control);
    }
    if (sec != NULL) {
        gtk_box_append(GTK_BOX(sec), r);
    }
    return r;
}

/* ---------- Listes déroulantes liées à un réglage ---------- */

typedef struct {
    const char *key;
    const int *values;
    guint count;
    int fallback;
} Choice;

static guint choice_index(KondoSettings *self, const Choice *c)
{
    int value = kondo_pref_int(self->db, c->key, c->fallback);
    for (guint i = 0; i < c->count; i++) {
        if (c->values[i] == value) {
            return i;
        }
    }
    for (guint i = 0; i < c->count; i++) {
        if (c->values[i] == c->fallback) {
            return i;
        }
    }
    return 0;
}

static void on_choice_changed(GtkDropDown *dropdown, GParamSpec *pspec, KondoSettings *self)
{
    (void)pspec;
    if (self->syncing) {
        return;
    }
    const Choice *c = g_object_get_data(G_OBJECT(dropdown), "choice");
    guint i = gtk_drop_down_get_selected(dropdown);
    if (c != NULL && i < c->count) {
        kondo_pref_set_int(self->db, c->key, c->values[i]);
        notify_changed(self);
    }
}

static GtkWidget *choice_dropdown(KondoSettings *self, const char *key, const char *const *labels, const int *values,
                                  int fallback)
{
    Choice *c = g_new0(Choice, 1);
    c->key = key;
    c->values = values;
    c->fallback = fallback;
    while (labels[c->count] != NULL) {
        c->count++;
    }
    GtkWidget *dropdown = gtk_drop_down_new_from_strings(labels);
    gtk_widget_add_css_class(dropdown, "st-select");
    g_object_set_data_full(G_OBJECT(dropdown), "choice", c, g_free);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), choice_index(self, c));
    g_signal_connect(dropdown, "notify::selected", G_CALLBACK(on_choice_changed), self);
    g_ptr_array_add(self->dropdowns, dropdown);
    return dropdown;
}

/* ---------- Composants système (F1.6) ---------- */

static void on_system_confirm(GObject *source, GAsyncResult *result, gpointer data)
{
    KondoSettings *self = data;
    gboolean show = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL) == 1;
    kondo_pref_set_int(self->db, KONDO_PREF_SHOW_SYSTEM, show);
    self->syncing = TRUE;
    gtk_switch_set_state(GTK_SWITCH(self->system_switch), show);
    gtk_switch_set_active(GTK_SWITCH(self->system_switch), show);
    self->syncing = FALSE;
    notify_changed(self);
}

static gboolean on_system_state_set(GtkSwitch *sw, gboolean state, KondoSettings *self)
{
    if (self->syncing) {
        return FALSE;
    }
    if (!state) {
        kondo_pref_set_int(self->db, KONDO_PREF_SHOW_SYSTEM, 0);
        gtk_switch_set_state(sw, FALSE);
        notify_changed(self);
        return TRUE;
    }
    GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", _("Afficher les composants système ?"));
    gtk_alert_dialog_set_detail(
        dialog, on_mac() ? _("D’autres logiciels en dépendent. Les supprimer peut empêcher des logiciels, des "
                             "périphériques ou macOS de fonctionner.")
                         : _("D’autres logiciels en dépendent (pilotes, runtimes Visual C++ et .NET). Les supprimer "
                             "peut empêcher des jeux, des pilotes ou Windows de démarrer."));
    const char *buttons[] = {_("Annuler"), _("Afficher"), NULL};
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_choose(dialog, GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(sw))), NULL, on_system_confirm, self);
    g_object_unref(dialog);
    return TRUE;
}

/* ---------- Listes modifiables : exceptions et exclusions ---------- */

/* Ligne d'une liste : icône, nom, précision grisée, contrôle facultatif, croix. */
static GtkWidget *list_item(const char *icon, const char *name, const char *sub, GtkWidget *control,
                            GtkWidget **remove)
{
    GtkWidget *item = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(item, "st-item");
    GtkWidget *image = gtk_image_new_from_icon_name(icon);
    gtk_widget_add_css_class(image, "st-item-icon");
    gtk_box_append(GTK_BOX(item), image);
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_hexpand(names, TRUE);
    GtkWidget *n = label(name, NULL, 0);
    gtk_label_set_wrap(GTK_LABEL(n), FALSE);
    gtk_label_set_ellipsize(GTK_LABEL(n), PANGO_ELLIPSIZE_MIDDLE);
    gtk_box_append(GTK_BOX(names), n);
    if (sub != NULL) {
        GtkWidget *s = label(sub, "st-sub", 0);
        gtk_label_set_wrap(GTK_LABEL(s), FALSE);
        gtk_box_append(GTK_BOX(names), s);
    }
    gtk_box_append(GTK_BOX(item), names);
    if (control != NULL) {
        gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
        gtk_box_append(GTK_BOX(item), control);
    }
    *remove = gtk_button_new_from_icon_name("kondo-x-symbolic");
    gtk_widget_add_css_class(*remove, "flat");
    gtk_widget_add_css_class(*remove, "st-x");
    gtk_widget_set_tooltip_text(*remove, _("Retirer"));
    gtk_box_append(GTK_BOX(item), *remove);
    return item;
}

static void clear_box(GtkWidget *box)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(box)) != NULL) {
        gtk_box_remove(GTK_BOX(box), child);
    }
}

/* Retire la ligne `index` du réglage-liste `key`. */
static void remove_line(KondoSettings *self, const char *key, guint index)
{
    g_autoptr(GPtrArray) lines = kondo_pref_lines(self->db, key);
    if (index < lines->len) {
        g_ptr_array_remove_index(lines, index);
        kondo_pref_set_lines(self->db, key, lines);
    }
    rebuild_lists(self);
    notify_changed(self);
}

static void on_remove_clicked(GtkButton *button, KondoSettings *self)
{
    const char *key = g_object_get_data(G_OBJECT(button), "key");
    guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "index"));
    remove_line(self, key, index);
}

static void on_exception_changed(GtkDropDown *dropdown, GParamSpec *pspec, KondoSettings *self)
{
    (void)pspec;
    guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(dropdown), "index"));
    g_autoptr(GPtrArray) lines = kondo_pref_lines(self->db, KONDO_PREF_DATA_EXCEPTIONS);
    if (index >= lines->len) {
        return;
    }
    char **f = lines->pdata[index];
    char **line = g_new0(char *, 3);
    line[0] = g_strdup(f[0]);
    line[1] = g_strdup_printf("%u", gtk_drop_down_get_selected(dropdown));
    g_ptr_array_index(lines, index) = line;
    g_strfreev(f);
    kondo_pref_set_lines(self->db, KONDO_PREF_DATA_EXCEPTIONS, lines);
    notify_changed(self);
}

static guint apps_of_publisher(KondoSettings *self, const char *publisher)
{
    guint count = 0;
    guint n = g_list_model_get_n_items(self->apps);
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(self->apps, i);
        count += g_strcmp0(kondo_item_get_app(it)->publisher, publisher) == 0;
    }
    return count;
}

static void wire_remove(KondoSettings *self, GtkWidget *remove, const char *key, guint index)
{
    g_object_set_data(G_OBJECT(remove), "key", (gpointer)key);
    g_object_set_data(G_OBJECT(remove), "index", GUINT_TO_POINTER(index));
    g_signal_connect(remove, "clicked", G_CALLBACK(on_remove_clicked), self);
}

static void fill_list(GtkWidget *list, GtkWidget *item)
{
    gtk_box_append(GTK_BOX(list), item);
    gtk_widget_set_visible(list, TRUE);
}

static void rebuild_lists(KondoSettings *self)
{
    clear_box(self->exceptions_list);
    clear_box(self->folders_list);
    clear_box(self->apps_list);
    gtk_widget_set_visible(self->exceptions_list, FALSE);
    gtk_widget_set_visible(self->folders_list, FALSE);
    gtk_widget_set_visible(self->apps_list, FALSE);

    g_autoptr(GPtrArray) exceptions = kondo_pref_lines(self->db, KONDO_PREF_DATA_EXCEPTIONS);
    for (guint i = 0; i < exceptions->len; i++) {
        char **f = exceptions->pdata[i];
        if (f[0] == NULL || f[1] == NULL) {
            continue;
        }
        guint count = apps_of_publisher(self, f[0]);
        g_autofree char *sub = g_strdup_printf(g_dngettext(NULL, "%u logiciel", "%u logiciels", count), count);
        const char *choices[] = {_("Garder"), _("Supprimer"), _("Demander"), NULL};
        GtkWidget *dropdown = gtk_drop_down_new_from_strings(choices);
        gtk_widget_add_css_class(dropdown, "st-select");
        gtk_widget_add_css_class(dropdown, "small");
        guint choice = (guint)CLAMP(atoi(f[1]), KONDO_DATA_KEEP, KONDO_DATA_ASK);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), choice);
        g_object_set_data(G_OBJECT(dropdown), "index", GUINT_TO_POINTER(i));
        g_signal_connect(dropdown, "notify::selected", G_CALLBACK(on_exception_changed), self);
        GtkWidget *remove = NULL;
        fill_list(self->exceptions_list, list_item("kondo-package-symbolic", f[0], sub, dropdown, &remove));
        wire_remove(self, remove, KONDO_PREF_DATA_EXCEPTIONS, i);
    }

    g_autoptr(GPtrArray) folders = kondo_pref_lines(self->db, KONDO_PREF_EXCLUDED_DIRS);
    for (guint i = 0; i < folders->len; i++) {
        char **f = folders->pdata[i];
        g_autofree char *shown = kondo_shorten_path(f[0]);
        GtkWidget *remove = NULL;
        fill_list(self->folders_list, list_item("kondo-folder-symbolic", shown, NULL, NULL, &remove));
        wire_remove(self, remove, KONDO_PREF_EXCLUDED_DIRS, i);
    }

    g_autoptr(GPtrArray) apps = kondo_pref_lines(self->db, KONDO_PREF_EXCLUDED_APPS);
    for (guint i = 0; i < apps->len; i++) {
        char **f = apps->pdata[i];
        if (f[0] == NULL || f[1] == NULL) {
            continue;
        }
        const char *publisher = f[2] != NULL && *f[2] != '\0' ? f[2] : NULL;
        GtkWidget *remove = NULL;
        fill_list(self->apps_list, list_item("kondo-package-symbolic", f[1], publisher, NULL, &remove));
        wire_remove(self, remove, KONDO_PREF_EXCLUDED_APPS, i);
    }
}

/* ---------- Choix dans une liste : éditeurs et logiciels détectés ---------- */

typedef struct {
    char *title;
    char *sub;
    char *line; /* ligne à ajouter au réglage */
} Pick;

static void pick_free(gpointer data)
{
    Pick *p = data;
    g_free(p->title);
    g_free(p->sub);
    g_free(p->line);
    g_free(p);
}

static int pick_compare(gconstpointer a, gconstpointer b)
{
    const Pick *pa = *(Pick *const *)a;
    const Pick *pb = *(Pick *const *)b;
    g_autofree char *ka = g_utf8_collate_key(pa->title, -1);
    g_autofree char *kb = g_utf8_collate_key(pb->title, -1);
    return strcmp(ka, kb);
}

static gboolean line_present(GPtrArray *lines, const char *first)
{
    for (guint i = 0; i < lines->len; i++) {
        char **f = lines->pdata[i];
        if (f[0] != NULL && g_strcmp0(f[0], first) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Éditeurs détectés sur la machine, sans ceux qui ont déjà une exception (F4.2). */
static GPtrArray *publisher_picks(KondoSettings *self)
{
    GPtrArray *picks = g_ptr_array_new_with_free_func(pick_free);
    g_autoptr(GPtrArray) existing = kondo_pref_lines(self->db, KONDO_PREF_DATA_EXCEPTIONS);
    g_autoptr(GHashTable) seen = g_hash_table_new(g_str_hash, g_str_equal);
    /* Nouvelle exception : l'inverse du réglage par défaut. */
    int opposite = kondo_pref_int(self->db, KONDO_PREF_DATA_DEFAULT, KONDO_DATA_KEEP) == KONDO_DATA_DELETE
                       ? KONDO_DATA_KEEP
                       : KONDO_DATA_DELETE;
    guint n = g_list_model_get_n_items(self->apps);
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(self->apps, i);
        const char *publisher = kondo_item_get_app(it)->publisher;
        if (publisher == NULL || *publisher == '\0' || strchr(publisher, '\t') != NULL ||
            g_hash_table_contains(seen, publisher) || line_present(existing, publisher)) {
            continue;
        }
        g_hash_table_add(seen, (gpointer)publisher);
        Pick *p = g_new0(Pick, 1);
        p->title = g_strdup(publisher);
        guint count = apps_of_publisher(self, publisher);
        p->sub = g_strdup_printf(g_dngettext(NULL, "%u logiciel", "%u logiciels", count), count);
        p->line = g_strdup_printf("%s\t%d", publisher, opposite);
        g_ptr_array_add(picks, p);
    }
    g_ptr_array_sort(picks, pick_compare);
    return picks;
}

static char *clean_field(const char *s)
{
    char *out = g_strdup(s != NULL ? s : "");
    g_strdelimit(out, "\t\n", ' ');
    return out;
}

/* Logiciels de l'inventaire, sans ceux déjà exclus (F3.4). */
static GPtrArray *app_picks(KondoSettings *self)
{
    GPtrArray *picks = g_ptr_array_new_with_free_func(pick_free);
    g_autoptr(GPtrArray) existing = kondo_pref_lines(self->db, KONDO_PREF_EXCLUDED_APPS);
    guint n = g_list_model_get_n_items(self->apps);
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(self->apps, i);
        const kd_app *app = kondo_item_get_app(it);
        if (app->id == NULL || strchr(app->id, '\t') != NULL || strchr(app->id, '\n') != NULL ||
            line_present(existing, app->id)) {
            continue;
        }
        Pick *p = g_new0(Pick, 1);
        p->title = g_strdup(app->name);
        p->sub = g_strdup(app->publisher);
        g_autofree char *name = clean_field(app->name);
        g_autofree char *publisher = clean_field(app->publisher);
        p->line = g_strdup_printf("%s\t%s\t%s", app->id, name, publisher);
        g_ptr_array_add(picks, p);
    }
    g_ptr_array_sort(picks, pick_compare);
    return picks;
}

typedef GPtrArray *(*PickSource)(KondoSettings *self);

typedef struct {
    KondoSettings *settings;
    const char *key;
    PickSource source;
    GtkWidget *popover;
    GtkWidget *search;
    GtkWidget *list;
    GPtrArray *picks;
} Picker;

static void picker_free(gpointer data)
{
    Picker *p = data;
    if (p->picks != NULL) {
        g_ptr_array_unref(p->picks);
    }
    g_free(p);
}

static gboolean pick_filter(GtkListBoxRow *row, gpointer data)
{
    Picker *p = data;
    const char *query = gtk_editable_get_text(GTK_EDITABLE(p->search));
    if (query == NULL || *query == '\0') {
        return TRUE;
    }
    Pick *pick = g_object_get_data(G_OBJECT(row), "pick");
    g_autofree char *q = g_utf8_casefold(query, -1);
    g_autofree char *t = g_utf8_casefold(pick->title, -1);
    g_autofree char *s = g_utf8_casefold(pick->sub != NULL ? pick->sub : "", -1);
    return strstr(t, q) != NULL || strstr(s, q) != NULL;
}

static void on_picker_search(GtkSearchEntry *entry, Picker *p)
{
    (void)entry;
    gtk_list_box_invalidate_filter(GTK_LIST_BOX(p->list));
}

static void on_picker_show(GtkPopover *popover, Picker *p)
{
    (void)popover;
    if (p->picks != NULL) {
        g_ptr_array_unref(p->picks);
    }
    p->picks = p->source(p->settings);
    gtk_list_box_remove_all(GTK_LIST_BOX(p->list));
    for (guint i = 0; i < p->picks->len; i++) {
        Pick *pick = p->picks->pdata[i];
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *t = label(pick->title, NULL, 0);
        gtk_label_set_wrap(GTK_LABEL(t), FALSE);
        gtk_label_set_ellipsize(GTK_LABEL(t), PANGO_ELLIPSIZE_END);
        gtk_box_append(GTK_BOX(box), t);
        if (pick->sub != NULL && *pick->sub != '\0') {
            GtkWidget *s = label(pick->sub, "st-sub", 0);
            gtk_label_set_wrap(GTK_LABEL(s), FALSE);
            gtk_label_set_ellipsize(GTK_LABEL(s), PANGO_ELLIPSIZE_END);
            gtk_box_append(GTK_BOX(box), s);
        }
        GtkWidget *row = gtk_list_box_row_new();
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        g_object_set_data(G_OBJECT(row), "pick", pick);
        gtk_list_box_append(GTK_LIST_BOX(p->list), row);
    }
    if (p->picks->len == 0) {
        GtkWidget *row = gtk_list_box_row_new();
        gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label(_("Rien à ajouter"), "st-sub", 0));
        static Pick none = {"", NULL, NULL};
        g_object_set_data(G_OBJECT(row), "pick", &none);
        gtk_list_box_append(GTK_LIST_BOX(p->list), row);
    }
    gtk_editable_set_text(GTK_EDITABLE(p->search), "");
    gtk_widget_grab_focus(p->search);
}

static void on_pick_activated(GtkListBox *list, GtkListBoxRow *row, Picker *p)
{
    (void)list;
    Pick *pick = g_object_get_data(G_OBJECT(row), "pick");
    if (pick == NULL || pick->line == NULL) {
        return;
    }
    g_autoptr(GPtrArray) lines = kondo_pref_lines(p->settings->db, p->key);
    g_ptr_array_add(lines, g_strsplit(pick->line, "\t", -1));
    kondo_pref_set_lines(p->settings->db, p->key, lines);
    gtk_popover_popdown(GTK_POPOVER(p->popover));
    rebuild_lists(p->settings);
    notify_changed(p->settings);
}

/* Bouton « Ajouter … » qui ouvre une liste filtrable. */
static GtkWidget *picker_button(KondoSettings *self, const char *text, const char *key, PickSource source)
{
    Picker *p = g_new0(Picker, 1);
    p->settings = self;
    p->key = key;
    p->source = source;
    GtkWidget *button = gtk_menu_button_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(box), gtk_image_new_from_icon_name("kondo-plus-symbolic"));
    gtk_box_append(GTK_BOX(box), gtk_label_new(text));
    gtk_menu_button_set_child(GTK_MENU_BUTTON(button), box);
    gtk_widget_add_css_class(button, "st-button");
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);

    p->popover = gtk_popover_new();
    gtk_widget_add_css_class(p->popover, "st-picker");
    GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    p->search = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(p->search), _("Rechercher"));
    g_signal_connect(p->search, "search-changed", G_CALLBACK(on_picker_search), p);
    gtk_box_append(GTK_BOX(inner), p->search);
    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroller), 280);
    gtk_widget_set_size_request(scroller, 320, -1);
    p->list = gtk_list_box_new();
    gtk_widget_add_css_class(p->list, "st-pick-list");
    gtk_list_box_set_filter_func(GTK_LIST_BOX(p->list), pick_filter, p, NULL);
    g_signal_connect(p->list, "row-activated", G_CALLBACK(on_pick_activated), p);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), p->list);
    gtk_box_append(GTK_BOX(inner), scroller);
    gtk_popover_set_child(GTK_POPOVER(p->popover), inner);
    g_signal_connect(p->popover, "show", G_CALLBACK(on_picker_show), p);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(button), p->popover);
    g_object_set_data_full(G_OBJECT(button), "picker", p, picker_free);
    return button;
}

/* Dossier exclu : choisi avec la fenêtre de sélection du système. */
static void on_folder_chosen(GObject *source, GAsyncResult *result, gpointer data)
{
    KondoSettings *self = data;
    g_autoptr(GFile) folder = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(source), result, NULL);
    g_autofree char *path = folder != NULL ? g_file_get_path(folder) : NULL;
    if (path == NULL || strchr(path, '\n') != NULL || strchr(path, '\t') != NULL) {
        return;
    }
    g_autoptr(GPtrArray) lines = kondo_pref_lines(self->db, KONDO_PREF_EXCLUDED_DIRS);
    if (!line_present(lines, path)) {
        char **line = g_new0(char *, 2);
        line[0] = g_steal_pointer(&path);
        g_ptr_array_add(lines, line);
        kondo_pref_set_lines(self->db, KONDO_PREF_EXCLUDED_DIRS, lines);
    }
    rebuild_lists(self);
    notify_changed(self);
}

static void on_add_folder(GtkButton *button, KondoSettings *self)
{
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Dossier à exclure"));
    gtk_file_dialog_set_accept_label(dialog, _("Exclure"));
    gtk_file_dialog_select_folder(dialog, GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button))), NULL, on_folder_chosen,
                                  self);
    g_object_unref(dialog);
}

/* Groupe : en-tête (titre, explication, bouton) puis la liste. */
static GtkWidget *group(GtkWidget *sec, const char *title, const char *hint, GtkWidget *button, GtkWidget **list)
{
    GtkWidget *g = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(g, "st-group");
    GtkWidget *head = row(NULL, title, hint, button);
    gtk_widget_add_css_class(head, "st-group-head");
    gtk_box_append(GTK_BOX(g), head);
    *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(*list, "st-list");
    gtk_box_append(GTK_BOX(g), *list);
    gtk_box_append(GTK_BOX(sec), g);
    return g;
}

/* ---------- Service administrateur (macOS, ADR-026) ---------- */

static void refresh_service(KondoSettings *self)
{
    if (self->service_label == NULL) {
        return;
    }
    kd_service_status status = kd_admin_service_status();
    const char *text = _("Service administrateur : non installé");
    gboolean installed = status == KD_SERVICE_ENABLED || status == KD_SERVICE_REQUIRES_APPROVAL;
    if (status == KD_SERVICE_ENABLED) {
        text = _("Service administrateur : installé");
    } else if (status == KD_SERVICE_REQUIRES_APPROVAL) {
        text = _("Service administrateur : en attente d’approbation");
    } else if (status == KD_SERVICE_UNAVAILABLE) {
        text = _("Service administrateur : indisponible hors de Kondo.app signé");
    }
    gtk_label_set_label(GTK_LABEL(self->service_label), text);
    gtk_widget_set_visible(self->service_button, installed);
}

static void on_service_remove(GtkButton *button, KondoSettings *self)
{
    (void)button;
    if (kd_admin_service_unregister() != KD_OK) {
        GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", _("Le service n’a pas pu être retiré"));
        gtk_alert_dialog_set_detail(dialog, kd_last_error());
        gtk_alert_dialog_show(dialog, GTK_WINDOW(gtk_widget_get_root(self->content)));
        g_object_unref(dialog);
    }
    refresh_service(self);
}

/* ---------- Sommaire qui suit le défilement ---------- */

static double section_y(KondoSettings *self, GtkWidget *sec)
{
    graphene_point_t out;
    if (!gtk_widget_compute_point(sec, self->column, &GRAPHENE_POINT_INIT(0, 0), &out)) {
        return 0;
    }
    return out.y;
}

static void on_nav_activated(GtkListBox *list, GtkListBoxRow *row, KondoSettings *self)
{
    (void)list;
    int i = gtk_list_box_row_get_index(row);
    if (i < 0 || (guint)i >= self->sections->len) {
        return;
    }
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self->scroller));
    gtk_adjustment_set_value(adj, section_y(self, self->sections->pdata[i]));
}

static void on_scrolled(GtkAdjustment *adj, KondoSettings *self)
{
    double value = gtk_adjustment_get_value(adj);
    /* Sommaire fixe : il descend avec le défilement. */
    gtk_widget_set_margin_top(self->nav, (int)value);
    guint current = 0;
    for (guint i = 0; i < self->sections->len; i++) {
        if (section_y(self, self->sections->pdata[i]) <= value + gtk_adjustment_get_page_size(adj) / 3) {
            current = i;
        }
    }
    /* En bas de page, la dernière section est la section courante. */
    if (value >= gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj) - 1 && self->sections->len > 0) {
        current = self->sections->len - 1;
    }
    GtkListBoxRow *row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(self->nav), (int)current);
    if (row != NULL && gtk_list_box_get_selected_row(GTK_LIST_BOX(self->nav)) != row) {
        gtk_list_box_select_row(GTK_LIST_BOX(self->nav), row);
    }
}

/* Largeur de la grille : sommaire 200, espace 64, colonne 720, marges 32. */
enum { GRID_WIDTH = 200 + 64 + 720 + 2 * 32 };

static void on_width_changed(GtkAdjustment *adj, KondoSettings *self)
{
    int side = MAX(0, ((int)gtk_adjustment_get_page_size(adj) - GRID_WIDTH) / 2);
    if (gtk_widget_get_margin_start(self->grid) != side) {
        gtk_widget_set_margin_start(self->grid, side);
        gtk_widget_set_margin_end(self->grid, side);
    }
}

/* ---------- Construction ---------- */

static void on_back(GtkButton *button, KondoSettings *self)
{
    (void)button;
    self->back(self->data);
}

static void on_rescue(GtkButton *button, KondoSettings *self)
{
    (void)button;
    if (self->rescue != NULL) {
        self->rescue(self->data);
    }
}

static const int SORT_VALUES[] = {KD_SORT_NAME, KD_SORT_SIZE, KD_SORT_PUBLISHER, KD_SORT_INSTALL_DATE, KD_SORT_LAST_USED};
static const int DEPTH_VALUES[] = {0, 1};
static const int TIMEOUT_VALUES[] = {5, 10, 20, 30, 60};
static const int END_VALUES[] = {KD_END_NOTHING, KD_END_QUIT, KD_END_SLEEP, KD_END_RESTART, KD_END_SHUTDOWN};
static const int DATA_VALUES[] = {KONDO_DATA_KEEP, KONDO_DATA_DELETE};
static const int COMPRESS_VALUES[] = {20, 40, 80};
static const int DELETE_VALUES[] = {100, 150, 300, 600};

static void build_sections(KondoSettings *self)
{
    /* Affichage. */
    GtkWidget *sec = section(self, _("Affichage"), NULL);
    const char *sorts[] = {_("Nom"), _("Taille"), _("Éditeur"), _("Date d’installation"), _("Dernière utilisation"),
                           NULL};
    row(sec, _("Trier la liste par"), NULL, choice_dropdown(self, KONDO_PREF_SORT, sorts, SORT_VALUES, KD_SORT_SIZE));

    /* Analyse. */
    sec = section(self, _("Analyse"), NULL);
    const char *depths[] = {_("Approfondi"), _("Rapide"), NULL};
    row(sec, _("Profondeur du scan"),
        on_mac() ? _("Approfondi cherche aussi les LaunchAgents, les outils d’aide, les reçus de paquets et le Dock")
                 : _("Approfondi cherche aussi les services, les tâches planifiées, les raccourcis et le registre"),
        choice_dropdown(self, KONDO_PREF_DEPTH, depths, DEPTH_VALUES, 0));
    GtkWidget *risk = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(risk, "st-risk");
    self->system_switch = gtk_switch_new();
    g_signal_connect(self->system_switch, "state-set", G_CALLBACK(on_system_state_set), self);
    GtkWidget *sys_row = row(NULL, _("Afficher les composants système"),
                             on_mac() ? _("Paquets Apple, extensions système, outils de développement d’Xcode")
                                      : _("Pilotes, runtimes Visual C++ et .NET"),
                             self->system_switch);
    gtk_widget_add_css_class(sys_row, "st-row-flat");
    gtk_box_append(GTK_BOX(risk), sys_row);
    GtkWidget *warn = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(warn, "st-warn");
    GtkWidget *warn_icon = gtk_image_new_from_icon_name("kondo-triangle-alert-symbolic");
    gtk_widget_set_valign(warn_icon, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(warn), warn_icon);
    g_autofree char *warn_text = g_strdup_printf(
        "<span weight=\"500\">%s</span> %s", _("D’autres logiciels en dépendent."),
        on_mac() ? _("Les désinstaller peut empêcher des logiciels, des périphériques ou macOS de fonctionner. Kondo "
                     "te demandera de confirmer avant de les afficher.")
                 : _("Les désinstaller peut empêcher des jeux, des pilotes ou Windows de démarrer. Kondo te demandera "
                     "de confirmer avant de les afficher."));
    GtkWidget *warn_label = label(NULL, NULL, 0);
    gtk_label_set_markup(GTK_LABEL(warn_label), warn_text);
    gtk_widget_set_hexpand(warn_label, TRUE);
    gtk_box_append(GTK_BOX(warn), warn_label);
    gtk_box_append(GTK_BOX(risk), warn);
    gtk_box_append(GTK_BOX(sec), risk);

    /* Désinstallation. */
    sec = section(self, _("Désinstallation"), NULL);
    const char *timeouts[] = {_("5 minutes"), _("10 minutes"), _("20 minutes"), _("30 minutes"), _("1 heure"), NULL};
    row(sec, _("Arrêter un désinstalleur bloqué après"), _("Kondo passe au logiciel suivant du lot"),
        choice_dropdown(self, KONDO_PREF_TIMEOUT, timeouts, TIMEOUT_VALUES, 10));
    const char *ends[] = {_("Ne rien faire"), _("Fermer Kondo"), _("Mettre en veille"), _("Redémarrer l’ordinateur"),
                          _("Éteindre l’ordinateur"), NULL};
    row(sec, _("À la fin d’une désinstallation groupée"), NULL,
        choice_dropdown(self, KONDO_PREF_END_ACTION, ends, END_VALUES, KD_END_NOTHING));

    /* Sécurité (macOS) : le service administrateur reste installé entre les lots. */
    if (on_mac()) {
        sec = section(self, _("Sécurité"),
                      _("Kondo fait ses opérations administrateur par un service que tu as autorisé une fois dans les "
                        "Réglages de macOS. Il reste installé entre les lots, mais n’agit que sur un lot que tu as "
                        "confirmé avec Touch ID ou ton mot de passe."));
        self->service_button = icon_button(NULL, _("Retirer"));
        g_signal_connect(self->service_button, "clicked", G_CALLBACK(on_service_remove), self);
        GtkWidget *r = row(sec, "", _("Si tu le retires, il sera réinstallé, avec ton accord, au prochain lot."),
                           self->service_button);
        GtkWidget *text = gtk_widget_get_first_child(r);
        self->service_label = gtk_widget_get_first_child(text);
    }

    /* Données personnelles (F4.2). */
    sec = section(self, _("Données personnelles"),
                  _("Sauvegardes, profils et paramètres qu’un logiciel laisse dans ton dossier utilisateur."));
    const char *data_choices[] = {_("Garder"), _("Supprimer"), NULL};
    row(sec, _("Par défaut, après une désinstallation"), NULL,
        choice_dropdown(self, KONDO_PREF_DATA_DEFAULT, data_choices, DATA_VALUES, KONDO_DATA_KEEP));
    group(sec, _("Exceptions"), _("Ces éditeurs ne suivent pas le réglage par défaut"),
          picker_button(self, _("Ajouter une exception"), KONDO_PREF_DATA_EXCEPTIONS, publisher_picks),
          &self->exceptions_list);

    /* Exclusions (F3.4). */
    sec = section(self, _("Exclusions"), _("Kondo ne propose jamais de nettoyer ce qui est ici."));
    GtkWidget *add_folder = icon_button("kondo-plus-symbolic", _("Ajouter un dossier"));
    g_signal_connect(add_folder, "clicked", G_CALLBACK(on_add_folder), self);
    group(sec, _("Dossiers exclus"), NULL, add_folder, &self->folders_list);
    group(sec, _("Logiciels exclus"), NULL,
          picker_button(self, _("Ajouter un logiciel"), KONDO_PREF_EXCLUDED_APPS, app_picks), &self->apps_list);

    /* Journaux (F7.4). */
    sec = section(self, _("Journaux"),
                  on_mac() ? _("Le détail de chaque désinstallation, pour annuler ou comprendre ce qui s’est passé. "
                               "Les durées comptent le temps d’utilisation réel du Mac.")
                           : _("Le détail de chaque désinstallation, pour annuler ou comprendre ce qui s’est passé. "
                               "Les durées comptent le temps d’utilisation réel du PC."));
    const char *compress[] = {_("20 h d’utilisation"), _("40 h d’utilisation"), _("80 h d’utilisation"), NULL};
    row(sec, _("Compresser un journal après"), NULL,
        choice_dropdown(self, KONDO_PREF_JOURNAL_COMPRESS, compress, COMPRESS_VALUES, 40));
    const char *deletes[] = {_("100 h d’utilisation"), _("150 h d’utilisation"), _("300 h d’utilisation"),
                             _("600 h d’utilisation"), NULL};
    row(sec, _("Supprimer un journal après"), NULL,
        choice_dropdown(self, KONDO_PREF_JOURNAL_DELETE, deletes, DELETE_VALUES, 150));

    /* Secours (F7.3). */
    sec = section(self, _("Secours"), NULL);
    GtkWidget *rescue = icon_button(NULL, _("Ouvrir le menu de secours"));
    g_signal_connect(rescue, "clicked", G_CALLBACK(on_rescue), self);
    gtk_widget_set_sensitive(rescue, self->rescue != NULL);
    row(sec,
        on_mac() ? _("Restaurer des préférences et services supprimés")
                 : _("Réappliquer des clés de registre, services et tâches supprimés"),
        _("Depuis le journal d’un lot de désinstallation"), rescue);
}

KondoSettings *kondo_settings_new(kd_db *db, GListModel *apps, KondoSettingsFn back, KondoSettingsFn changed,
                                  KondoSettingsFn rescue, gpointer data)
{
    KondoSettings *self = g_new0(KondoSettings, 1);
    self->db = db;
    self->apps = g_object_ref(apps);
    self->back = back;
    self->changed = changed;
    self->rescue = rescue;
    self->data = data;
    self->sections = g_ptr_array_new();
    self->dropdowns = g_ptr_array_new();

    self->scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(self->scroller, TRUE);
    gtk_widget_add_css_class(self->scroller, "settings");
    self->content = self->scroller;

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    /* Sommaire et colonne centrés par des marges calculées sur la largeur
     * visible (on_width_changed) : un simple centrage laisserait les textes
     * repliés élargir la grille. */
    GtkWidget *grid = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 64);
    gtk_widget_add_css_class(grid, "st-page");
    self->grid = grid;
    self->nav = gtk_list_box_new();
    gtk_widget_add_css_class(self->nav, "nav");
    gtk_widget_add_css_class(self->nav, "st-nav");
    gtk_widget_set_size_request(self->nav, 200, -1);
    gtk_widget_set_valign(self->nav, GTK_ALIGN_START);
    g_signal_connect(self->nav, "row-activated", G_CALLBACK(on_nav_activated), self);
    gtk_box_append(GTK_BOX(grid), self->nav);
    self->column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 56);
    gtk_widget_set_size_request(self->column, 720, -1);
    gtk_widget_set_hexpand(self->column, FALSE);
    gtk_box_append(GTK_BOX(grid), self->column);
    gtk_box_append(GTK_BOX(page), grid);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(self->scroller), page);
    g_signal_connect(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self->scroller)), "value-changed",
                     G_CALLBACK(on_scrolled), self);
    g_signal_connect(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(self->scroller)), "changed",
                     G_CALLBACK(on_width_changed), self);

    build_sections(self);
    gtk_list_box_select_row(GTK_LIST_BOX(self->nav), gtk_list_box_get_row_at_index(GTK_LIST_BOX(self->nav), 0));

    self->header_start = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *back_btn = gtk_button_new();
    GtkWidget *back_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(back_box), gtk_image_new_from_icon_name("kondo-arrow-left-symbolic"));
    gtk_box_append(GTK_BOX(back_box), gtk_label_new(_("Retour")));
    gtk_button_set_child(GTK_BUTTON(back_btn), back_box);
    gtk_widget_add_css_class(back_btn, "flat");
    gtk_widget_add_css_class(back_btn, "rv-back");
    gtk_widget_set_tooltip_text(back_btn, _("Revenir à la liste (Échap)"));
    g_signal_connect(back_btn, "clicked", G_CALLBACK(on_back), self);
    gtk_box_append(GTK_BOX(self->header_start), back_btn);
    GtkWidget *title = gtk_label_new(_("Paramètres"));
    gtk_widget_add_css_class(title, "st-title");
    gtk_box_append(GTK_BOX(self->header_start), title);

    g_object_ref_sink(self->content);
    g_object_ref_sink(self->header_start);
    kondo_settings_refresh(self);
    return self;
}

void kondo_settings_refresh(KondoSettings *self)
{
    self->syncing = TRUE;
    for (guint i = 0; i < self->dropdowns->len; i++) {
        GtkDropDown *dropdown = self->dropdowns->pdata[i];
        const Choice *c = g_object_get_data(G_OBJECT(dropdown), "choice");
        gtk_drop_down_set_selected(dropdown, choice_index(self, c));
    }
    gboolean show = kondo_pref_int(self->db, KONDO_PREF_SHOW_SYSTEM, 0) != 0;
    gtk_switch_set_state(GTK_SWITCH(self->system_switch), show);
    gtk_switch_set_active(GTK_SWITCH(self->system_switch), show);
    self->syncing = FALSE;
    rebuild_lists(self);
    refresh_service(self);
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self->scroller)), 0);
}

void kondo_settings_free(KondoSettings *self)
{
    if (self == NULL) {
        return;
    }
    g_object_unref(self->apps);
    g_ptr_array_unref(self->sections);
    g_ptr_array_unref(self->dropdowns);
    g_object_unref(self->content);
    g_object_unref(self->header_start);
    g_free(self);
}

GtkWidget *kondo_settings_get_content(KondoSettings *self)
{
    return self->content;
}

GtkWidget *kondo_settings_get_header_start(KondoSettings *self)
{
    return self->header_start;
}
