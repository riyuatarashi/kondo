// SPDX-License-Identifier: GPL-3.0-only
// Fenêtre principale : liste des logiciels (maquette 01, tranche 1).
#include "kondo-window.h"

#include <glib/gi18n.h>
#include <stdlib.h>

#include "config.h"
#include "format.h"
#include "prefs.h"
#include "kondo-item.h"
#include "kondo-review.h"
#include "kondo-run.h"
#include "kondo-settings.h"
#include "kondo-simulation.h"

/* Largeurs des colonnes, partagées par l'en-tête et les lignes. */
enum {
    COL_CHECK = 48,
    COL_SOURCE = 170,
    COL_SIZE = 110,
    COL_LAST = 170,
    COL_INSTALLED = 130,
    COL_GAP = 24,
    ICON_PIXELS = 64, /* 32 points, écran Retina */
    MIN_WIDTH = 1280, /* taille minimale de la fenêtre (ADR-020) */
    MIN_HEIGHT = 800,
};

/* ---------- Travaux en arrière-plan ---------- */

/* État partagé avec les threads : annulation et accès à la fenêtre si elle existe encore. */
typedef struct {
    volatile int cancel;
    GWeakRef window;
} KondoJobs;

static KondoJobs *jobs_new(KondoWindow *window)
{
    KondoJobs *jobs = g_atomic_rc_box_new0(KondoJobs);
    g_weak_ref_init(&jobs->window, window);
    return jobs;
}

static void jobs_clear(gpointer data)
{
    KondoJobs *jobs = data;
    g_weak_ref_clear(&jobs->window);
}

static void jobs_unref(KondoJobs *jobs)
{
    g_atomic_rc_box_release_full(jobs, jobs_clear);
}

/* ---------- Fenêtre ---------- */

struct _KondoWindow {
    GtkApplicationWindow parent_instance;

    GtkHeaderBar *header;
    GtkLabel *shortcut_label;
    GtkText *search_text;
    GtkListBox *nav_list;
    GtkListBoxRow *nav_all;
    GtkListBoxRow *nav_source;
    GtkLabel *source_label;
    GtkLabel *count_all;
    GtkLabel *count_source;
    GtkLabel *title_label;
    GtkLabel *summary_label;
    GtkToggleButton *chip_all;
    GtkToggleButton *chip_big;
    GtkLabel *chip_all_count;
    GtkLabel *chip_big_count;
    GtkSwitch *system_switch;
    GtkDropDown *sort_dropdown;
    GtkBox *list_header;
    GtkCheckButton *select_all;
    GtkStack *list_stack;
    GtkListView *list_view;
    GtkLabel *empty_label;
    GtkRevealer *selection_revealer;
    GtkLabel *selection_label;
    GtkLabel *uninstall_label;
    GtkLabel *version_label;
    GtkStack *main_stack;
    GtkStack *header_start_stack;
    GtkStack *header_center_stack;
    GtkStack *header_end_stack;
    KondoReview *review;
    KondoSimulation *simulation;
    KondoRun *run;
    KondoSettings *settings;
    GtkOverlay *root_overlay;
    GtkWidget *root_box;

    GtkWidget *head_arrows[5]; /* une flèche par clé de tri */

    kd_db *db;
    KondoJobs *jobs;
    GListStore *store;
    GtkFilterListModel *filtered;
    GtkSortListModel *sorted;
    GtkCustomFilter *filter;
    GtkCustomSorter *sorter;

    char *query;
    GHashTable *excluded_apps; /* identifiants des logiciels exclus (F3.4) */
    char *scan_signature;      /* profondeur et dossiers exclus en vigueur */
    kd_sort_key sort_key;
    gboolean descending;
    gboolean show_system;
    gboolean loaded;
    gboolean syncing;       /* garde contre les boucles de signaux */
    guint refresh_source;   /* mise à jour groupée pendant le scan */
};

G_DEFINE_FINAL_TYPE(KondoWindow, kondo_window, GTK_TYPE_APPLICATION_WINDOW)

static void refresh_all(KondoWindow *self);
static void schedule_refresh(KondoWindow *self);

static gboolean is_mac(void)
{
#ifdef __APPLE__
    return TRUE;
#else
    return FALSE;
#endif
}

static gint64 one_go(void)
{
    gint64 b = kondo_size_base();
    return b * b * b;
}

/* ---------- Filtre et tri (F1.6, F2.1, F2.2) ---------- */

static gboolean filter_func(gpointer item, gpointer data)
{
    KondoWindow *self = data;
    KondoItem *it = item;
    const kd_app *app = kondo_item_get_app(it);
    if (app->is_system && !self->show_system) {
        return FALSE;
    }
    if (!kd_app_matches(app, self->query)) {
        return FALSE;
    }
    if (gtk_toggle_button_get_active(self->chip_big) && kondo_item_get_size(it) < one_go()) {
        return FALSE;
    }
    return TRUE;
}

static gboolean value_unknown(KondoItem *it, kd_sort_key key)
{
    const kd_app *app = kondo_item_get_app(it);
    switch (key) {
    case KD_SORT_SIZE:
        return kondo_item_get_size(it) < 0;
    case KD_SORT_INSTALL_DATE:
        return app->install_date == 0;
    case KD_SORT_LAST_USED:
        return app->last_used == 0;
    default:
        return FALSE;
    }
}

static int sort_func(gconstpointer a, gconstpointer b, gpointer data)
{
    KondoWindow *self = data;
    KondoItem *ia = KONDO_ITEM((gpointer)a);
    KondoItem *ib = KONDO_ITEM((gpointer)b);
    /* Valeur inconnue : toujours en fin de liste, quel que soit le sens. */
    gboolean ua = value_unknown(ia, self->sort_key);
    gboolean ub = value_unknown(ib, self->sort_key);
    int c;
    if (ua != ub) {
        c = ua ? 1 : -1;
    } else {
        c = kd_app_compare(kondo_item_get_app(ia), kondo_item_get_app(ib), self->sort_key, kondo_item_get_size(ia),
                           kondo_item_get_size(ib));
        if (self->descending) {
            c = -c;
        }
    }
    return c < 0 ? GTK_ORDERING_SMALLER : (c > 0 ? GTK_ORDERING_LARGER : GTK_ORDERING_EQUAL);
}

static void filter_changed(KondoWindow *self)
{
    gtk_filter_changed(GTK_FILTER(self->filter), GTK_FILTER_CHANGE_DIFFERENT);
    refresh_all(self);
}

/* Sens par défaut d'une clé : les plus gros et les plus récents d'abord. */
static gboolean default_descending(kd_sort_key key)
{
    return key == KD_SORT_SIZE || key == KD_SORT_INSTALL_DATE || key == KD_SORT_LAST_USED;
}

static void apply_sort(KondoWindow *self, kd_sort_key key, gboolean descending)
{
    self->sort_key = key;
    self->descending = descending;
    for (int k = 0; k < 5; k++) {
        if (self->head_arrows[k] == NULL) {
            continue;
        }
        gtk_widget_set_visible(self->head_arrows[k], k == (int)key);
        GtkWidget *button = gtk_widget_get_ancestor(self->head_arrows[k], GTK_TYPE_BUTTON);
        if (k == (int)key) {
            gtk_widget_add_css_class(button, "sorted");
        } else {
            gtk_widget_remove_css_class(button, "sorted");
        }
        gtk_image_set_from_icon_name(GTK_IMAGE(self->head_arrows[k]),
                                     descending ? "kondo-arrow-down-symbolic" : "kondo-arrow-up-symbolic");
    }
    self->syncing = TRUE;
    gtk_drop_down_set_selected(self->sort_dropdown, (guint)key);
    self->syncing = FALSE;
    gtk_sorter_changed(GTK_SORTER(self->sorter), GTK_SORTER_CHANGE_DIFFERENT);
}

static void on_sort_dropdown_changed(KondoWindow *self)
{
    if (self->syncing) {
        return;
    }
    kd_sort_key key = (kd_sort_key)gtk_drop_down_get_selected(self->sort_dropdown);
    apply_sort(self, key, default_descending(key));
}

static void on_header_clicked(GtkButton *button, KondoWindow *self)
{
    kd_sort_key key = (kd_sort_key)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "sort-key"));
    gboolean descending = key == self->sort_key ? !self->descending : default_descending(key);
    apply_sort(self, key, descending);
}

/* ---------- Mises à jour de l'affichage ---------- */

static void update_counts(KondoWindow *self)
{
    guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
    guint all = 0, matching = 0, big = 0;
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->store), i);
        const kd_app *app = kondo_item_get_app(it);
        if (app->is_system && !self->show_system) {
            continue;
        }
        all++;
        if (kd_app_matches(app, self->query)) {
            matching++;
            if (kondo_item_get_size(it) >= one_go()) {
                big++;
            }
        }
    }
    g_autofree char *s_all = g_strdup_printf("%u", all);
    g_autofree char *s_matching = g_strdup_printf("%u", matching);
    g_autofree char *s_big = g_strdup_printf("%u", big);
    gtk_label_set_label(self->count_all, s_all);
    gtk_label_set_label(self->count_source, s_all);
    gtk_label_set_label(self->chip_all_count, s_matching);
    gtk_label_set_label(self->chip_big_count, s_big);

    /* « 8 logiciels · 56,7 Go au total » sur la vue filtrée. */
    guint shown = g_list_model_get_n_items(G_LIST_MODEL(self->filtered));
    gint64 total = 0;
    for (guint i = 0; i < shown; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->filtered), i);
        gint64 size = kondo_item_get_size(it);
        total += size > 0 ? size : 0;
    }
    g_autofree char *count = g_strdup_printf(ngettext("%u logiciel", "%u logiciels", shown), shown);
    g_autofree char *size = kondo_format_size(total);
    g_autofree char *markup =
        g_markup_printf_escaped(_("<span weight=\"500\" foreground=\"#171717\">%s</span> · %s au total"), count, size);
    gtk_label_set_markup(self->summary_label, markup);
}

static void update_selection(KondoWindow *self)
{
    guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
    guint selected = 0;
    gint64 total = 0;
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->store), i);
        if (kondo_item_get_selected(it)) {
            selected++;
            gint64 size = kondo_item_get_size(it);
            total += size > 0 ? size : 0;
        }
    }
    gtk_revealer_set_reveal_child(self->selection_revealer, selected > 0);
    if (selected > 0) {
        g_autofree char *count = g_strdup_printf(ngettext("%u sélectionné", "%u sélectionnés", selected), selected);
        g_autofree char *size = kondo_format_size(total);
        g_autofree char *markup =
            g_markup_printf_escaped(_("<span weight=\"500\">%s</span> <span foreground=\"#737373\">· ≈ %s à libérer</span>"), count, size);
        gtk_label_set_markup(self->selection_label, markup);
        g_autofree char *action =
            g_strdup_printf(ngettext("Désinstaller %u logiciel", "Désinstaller %u logiciels", selected), selected);
        gtk_label_set_label(self->uninstall_label, action);
    }

    /* Case « tout sélectionner » : état des logiciels affichés. */
    guint shown = g_list_model_get_n_items(G_LIST_MODEL(self->filtered));
    guint shown_selected = 0;
    for (guint i = 0; i < shown; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->filtered), i);
        shown_selected += kondo_item_get_selected(it) ? 1 : 0;
    }
    self->syncing = TRUE;
    gtk_check_button_set_active(self->select_all, shown > 0 && shown_selected == shown);
    gtk_check_button_set_inconsistent(self->select_all, shown_selected > 0 && shown_selected < shown);
    self->syncing = FALSE;
}

static void update_view(KondoWindow *self)
{
    if (!self->loaded) {
        gtk_stack_set_visible_child_name(self->list_stack, "loading");
        return;
    }
    if (g_list_model_get_n_items(G_LIST_MODEL(self->filtered)) > 0) {
        gtk_stack_set_visible_child_name(self->list_stack, "list");
        return;
    }
    g_autofree char *text = NULL;
    if (self->query != NULL && self->query[0] != '\0') {
        text = g_strdup_printf(_("Aucun logiciel ne correspond à « %s »."), self->query);
    } else {
        text = g_strdup(_("Aucun logiciel à afficher."));
    }
    gtk_label_set_label(self->empty_label, text);
    gtk_stack_set_visible_child_name(self->list_stack, "empty");
}

static void refresh_all(KondoWindow *self)
{
    update_counts(self);
    update_selection(self);
    update_view(self);
}

static gboolean refresh_cb(gpointer data)
{
    KondoWindow *self = data;
    self->refresh_source = 0;
    refresh_all(self);
    return G_SOURCE_REMOVE;
}

static void schedule_refresh(KondoWindow *self)
{
    if (self->refresh_source == 0) {
        self->refresh_source = g_timeout_add(250, refresh_cb, self);
    }
}

/* ---------- Lignes de la liste ---------- */

static gboolean is_excluded(KondoWindow *self, KondoItem *item)
{
    const char *id = kondo_item_get_app(item)->id;
    return id != NULL && g_hash_table_contains(self->excluded_apps, id);
}

typedef struct {
    GtkWidget *row;
    GtkWidget *check;
    GtkWidget *picture;
    GtkWidget *initial;
    GtkWidget *name;
    GtkWidget *publisher;
    GtkWidget *source;
    GtkWidget *size;
    GtkWidget *estimate;
    GtkWidget *last;
    GtkWidget *installed;
    KondoItem *item; /* non possédé, valide entre bind et unbind */
} RowWidgets;

static void row_update_size(RowWidgets *w)
{
    gint64 size = kondo_item_get_size(w->item);
    if (size < 0) {
        gtk_label_set_label(GTK_LABEL(w->size), "…");
        gtk_widget_set_visible(w->estimate, FALSE);
        return;
    }
    g_autofree char *text = kondo_format_size(size);
    if (kondo_item_is_estimate(w->item)) {
        g_autofree char *approx = g_strdup_printf("≈ %s", text);
        gtk_label_set_label(GTK_LABEL(w->size), approx);
        gtk_widget_add_css_class(w->size, "estimated");
        gtk_widget_set_visible(w->estimate, TRUE);
    } else {
        gtk_label_set_label(GTK_LABEL(w->size), text);
        gtk_widget_remove_css_class(w->size, "estimated");
        gtk_widget_set_visible(w->estimate, FALSE);
    }
}

static void row_update_icon(RowWidgets *w)
{
    GdkPaintable *icon = kondo_item_get_icon(w->item);
    gtk_picture_set_paintable(GTK_PICTURE(w->picture), icon);
    gtk_widget_set_visible(w->picture, icon != NULL);
    gtk_widget_set_visible(w->initial, icon == NULL);
}

/* Ligne cochée : fond gris clair, comme sur la maquette. */
static void row_update_checked(RowWidgets *w, gboolean checked)
{
    if (checked) {
        gtk_widget_add_css_class(w->row, "checked");
    } else {
        gtk_widget_remove_css_class(w->row, "checked");
    }
}

static void on_item_size(KondoItem *item, GParamSpec *pspec, RowWidgets *w)
{
    (void)item;
    (void)pspec;
    row_update_size(w);
}

static void on_item_icon(KondoItem *item, GParamSpec *pspec, RowWidgets *w)
{
    (void)item;
    (void)pspec;
    row_update_icon(w);
}

static void on_item_selected(KondoItem *item, GParamSpec *pspec, RowWidgets *w)
{
    (void)pspec;
    gboolean active = kondo_item_get_selected(item);
    row_update_checked(w, active);
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->check)) != active) {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(w->check), active);
    }
}

static void on_row_check_toggled(GtkCheckButton *check, RowWidgets *w)
{
    if (w->item == NULL) {
        return;
    }
    gboolean active = gtk_check_button_get_active(check);
    row_update_checked(w, active);
    if (kondo_item_get_selected(w->item) != active) {
        kondo_item_set_selected(w->item, active);
        KondoWindow *self = KONDO_WINDOW(gtk_widget_get_root(GTK_WIDGET(check)));
        update_selection(self);
    }
}

static GtkWidget *fixed_label(int width, float xalign, const char *css_class)
{
    GtkWidget *label = gtk_label_new(NULL);
    gtk_widget_set_size_request(label, width, -1);
    gtk_label_set_xalign(GTK_LABEL(label), xalign);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    if (css_class != NULL) {
        gtk_widget_add_css_class(label, css_class);
    }
    return label;
}

static void setup_row(GtkSignalListItemFactory *factory, GtkListItem *li, KondoWindow *self)
{
    (void)factory;
    (void)self;
    RowWidgets *w = g_new0(RowWidgets, 1);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(row, "app-row");
    w->row = row;

    w->check = gtk_check_button_new();
    gtk_widget_set_size_request(w->check, COL_CHECK, -1);
    gtk_widget_set_halign(w->check, GTK_ALIGN_START);
    gtk_widget_set_valign(w->check, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(w->check, "col-check");
    g_signal_connect(w->check, "toggled", G_CALLBACK(on_row_check_toggled), w);
    gtk_box_append(GTK_BOX(row), w->check);

    /* Icône extraite, ou initiale en attendant (F1.4). */
    GtkWidget *icon = gtk_overlay_new();
    gtk_widget_add_css_class(icon, "app-icon");
    gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
    w->initial = gtk_label_new(NULL);
    gtk_widget_add_css_class(w->initial, "initial");
    gtk_overlay_set_child(GTK_OVERLAY(icon), w->initial);
    w->picture = gtk_picture_new();
    gtk_picture_set_content_fit(GTK_PICTURE(w->picture), GTK_CONTENT_FIT_CONTAIN);
    gtk_picture_set_can_shrink(GTK_PICTURE(w->picture), TRUE);
    gtk_overlay_add_overlay(GTK_OVERLAY(icon), w->picture);
    gtk_box_append(GTK_BOX(row), icon);

    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(names, TRUE);
    gtk_widget_set_valign(names, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(names, "names");
    w->name = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(w->name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(w->name), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(w->name, "app-name");
    w->publisher = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(w->publisher), 0);
    gtk_label_set_ellipsize(GTK_LABEL(w->publisher), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(w->publisher, "app-publisher");
    gtk_box_append(GTK_BOX(names), w->name);
    gtk_box_append(GTK_BOX(names), w->publisher);
    gtk_box_append(GTK_BOX(row), names);

    w->source = fixed_label(COL_SOURCE, 0, "cell");
    gtk_widget_add_css_class(w->source, "muted");
    gtk_box_append(GTK_BOX(row), w->source);

    GtkWidget *size_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(size_box, COL_SIZE, -1);
    gtk_widget_set_valign(size_box, GTK_ALIGN_CENTER);
    w->size = fixed_label(COL_SIZE, 1, "size");
    w->estimate = fixed_label(COL_SIZE, 1, "estimate");
    gtk_label_set_label(GTK_LABEL(w->estimate), _("estimation"));
    gtk_box_append(GTK_BOX(size_box), w->size);
    gtk_box_append(GTK_BOX(size_box), w->estimate);
    gtk_box_append(GTK_BOX(row), size_box);

    w->last = fixed_label(COL_LAST, 0, "cell");
    gtk_widget_set_margin_start(w->last, COL_GAP);
    w->installed = fixed_label(COL_INSTALLED, 0, "cell");
    gtk_widget_add_css_class(w->installed, "muted");
    gtk_box_append(GTK_BOX(row), w->last);
    gtk_box_append(GTK_BOX(row), w->installed);

    g_object_set_data_full(G_OBJECT(li), "row-widgets", w, g_free);
    gtk_list_item_set_child(li, row);
}

static void bind_row(GtkSignalListItemFactory *factory, GtkListItem *li, KondoWindow *self)
{
    (void)factory;
    RowWidgets *w = g_object_get_data(G_OBJECT(li), "row-widgets");
    KondoItem *item = gtk_list_item_get_item(li);
    const kd_app *app = kondo_item_get_app(item);
    w->item = NULL; /* pas de réaction aux cases pendant le remplissage */

    gtk_label_set_label(GTK_LABEL(w->name), app->name);
    gtk_widget_set_tooltip_text(w->name, app->name);
    gtk_label_set_label(GTK_LABEL(w->publisher), app->publisher ? app->publisher : "");
    gtk_widget_set_visible(w->publisher, app->publisher != NULL);
    gtk_label_set_label(GTK_LABEL(w->source), app->source == KD_SOURCE_MAC ? _("Mac") : _("Windows"));

    gunichar first = g_unichar_toupper(g_utf8_get_char_validated(app->name, -1));
    char initial[8] = {0};
    if (first != (gunichar)-1 && first != (gunichar)-2) {
        g_unichar_to_utf8(first, initial);
    }
    gtk_label_set_label(GTK_LABEL(w->initial), initial);

    gint64 now = g_get_real_time() / G_USEC_PER_SEC;
    g_autofree char *last = app->last_used ? kondo_format_relative(app->last_used, now) : g_strdup("—");
    g_autofree char *installed = app->install_date ? kondo_format_date(app->install_date) : g_strdup("—");
    gtk_label_set_label(GTK_LABEL(w->last), last);
    gtk_label_set_label(GTK_LABEL(w->installed), installed);

    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->check), kondo_item_get_selected(item));
    row_update_checked(w, kondo_item_get_selected(item));
    /* Logiciel exclu dans les paramètres : il ne peut pas aller à la corbeille (F3.4). */
    gboolean excluded = app->id != NULL && g_hash_table_contains(self->excluded_apps, app->id);
    gtk_widget_set_sensitive(w->check, !excluded);
    gtk_widget_set_tooltip_text(w->check, excluded ? _("Exclu dans les paramètres") : NULL);
    w->item = item;
    row_update_size(w);
    row_update_icon(w);
    g_signal_connect(item, "notify::size", G_CALLBACK(on_item_size), w);
    g_signal_connect(item, "notify::icon", G_CALLBACK(on_item_icon), w);
    g_signal_connect(item, "notify::selected", G_CALLBACK(on_item_selected), w);
}

static void unbind_row(GtkSignalListItemFactory *factory, GtkListItem *li, KondoWindow *self)
{
    (void)factory;
    (void)self;
    RowWidgets *w = g_object_get_data(G_OBJECT(li), "row-widgets");
    KondoItem *item = gtk_list_item_get_item(li);
    if (item != NULL) {
        g_signal_handlers_disconnect_by_data(item, w);
    }
    w->item = NULL;
}

/* Entrée ou double-clic sur une ligne : coche ou décoche (F8.4). */
static void on_row_activated(GtkListView *view, guint position, KondoWindow *self)
{
    (void)view;
    g_autoptr(KondoItem) item = g_list_model_get_item(G_LIST_MODEL(self->sorted), position);
    if (item != NULL && !is_excluded(self, item)) {
        kondo_item_set_selected(item, !kondo_item_get_selected(item));
        update_selection(self);
    }
}

/* ---------- En-tête de la liste ---------- */

static GtkWidget *header_button(KondoWindow *self, const char *label, kd_sort_key key, int width, gboolean end)
{
    GtkWidget *button = gtk_button_new();
    gtk_widget_add_css_class(button, "flat");
    gtk_widget_add_css_class(button, "col-head");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_halign(box, end ? GTK_ALIGN_END : GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), gtk_label_new(label));
    GtkWidget *arrow = gtk_image_new_from_icon_name("kondo-arrow-down-symbolic");
    gtk_widget_set_visible(arrow, FALSE);
    gtk_box_append(GTK_BOX(box), arrow);
    gtk_button_set_child(GTK_BUTTON(button), box);
    if (width > 0) {
        gtk_widget_set_size_request(button, width, -1);
    }
    g_object_set_data(G_OBJECT(button), "sort-key", GINT_TO_POINTER(key));
    g_signal_connect(button, "clicked", G_CALLBACK(on_header_clicked), self);
    self->head_arrows[key] = arrow;
    return button;
}

static void build_header(KondoWindow *self)
{
    gtk_widget_set_size_request(GTK_WIDGET(self->select_all), COL_CHECK, -1);

    GtkWidget *name = header_button(self, _("Nom"), KD_SORT_NAME, -1, FALSE);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_box_append(self->list_header, name);

    GtkWidget *source = fixed_label(COL_SOURCE, 0, "col-label");
    gtk_label_set_label(GTK_LABEL(source), _("Provenance"));
    gtk_box_append(self->list_header, source);

    gtk_box_append(self->list_header, header_button(self, _("Taille"), KD_SORT_SIZE, COL_SIZE, TRUE));

    GtkWidget *last = header_button(self, _("Dernière utilisation"), KD_SORT_LAST_USED, COL_LAST, FALSE);
    gtk_widget_set_margin_start(last, COL_GAP);
    GtkWidget *installed = header_button(self, _("Installé le"), KD_SORT_INSTALL_DATE, COL_INSTALLED, FALSE);
    gtk_box_append(self->list_header, last);
    gtk_box_append(self->list_header, installed);
}

/* ---------- Signaux de l'interface ---------- */

static void on_search_changed(KondoWindow *self)
{
    g_free(self->query);
    self->query = g_strdup(gtk_editable_get_text(GTK_EDITABLE(self->search_text)));
    filter_changed(self);
}

static void on_chip_toggled(KondoWindow *self, GtkToggleButton *button)
{
    if (gtk_toggle_button_get_active(button)) {
        filter_changed(self);
    }
}

static void on_nav_selected(KondoWindow *self, GtkListBoxRow *row)
{
    if (row == NULL) {
        return;
    }
    /* Une seule provenance dans la tranche 1 : le titre change, la liste reste la même. */
    if (row == self->nav_source) {
        gtk_label_set_label(self->title_label, gtk_label_get_label(self->source_label));
    } else {
        gtk_label_set_label(self->title_label, _("Tous les logiciels"));
    }
    filter_changed(self);
}

static void on_select_all_toggled(KondoWindow *self)
{
    if (self->syncing) {
        return;
    }
    gboolean active = gtk_check_button_get_active(self->select_all);
    guint shown = g_list_model_get_n_items(G_LIST_MODEL(self->filtered));
    for (guint i = 0; i < shown; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->filtered), i);
        kondo_item_set_selected(it, active && !is_excluded(self, it));
    }
    update_selection(self);
}

static void on_unselect_all(KondoWindow *self)
{
    guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->store), i);
        kondo_item_set_selected(it, FALSE);
    }
    update_selection(self);
}

/* Afficher les composants système demande une confirmation explicite (F1.6). */
static void on_system_confirm(GObject *source, GAsyncResult *result, gpointer data)
{
    KondoWindow *self = data;
    int button = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL);
    gboolean show = button == 1;
    self->show_system = show;
    kondo_pref_set_int(self->db, KONDO_PREF_SHOW_SYSTEM, show);
    gtk_switch_set_state(self->system_switch, show);
    gtk_switch_set_active(self->system_switch, show);
    filter_changed(self);
    g_object_unref(self);
}

static gboolean on_system_state_set(KondoWindow *self, gboolean state)
{
    if (self->syncing) {
        return FALSE;
    }
    if (!state) {
        self->show_system = FALSE;
        kondo_pref_set_int(self->db, KONDO_PREF_SHOW_SYSTEM, 0);
        gtk_switch_set_state(self->system_switch, FALSE);
        filter_changed(self);
        return TRUE;
    }
    if (self->show_system) {
        return FALSE;
    }
    GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", _("Afficher les composants système ?"));
    gtk_alert_dialog_set_detail(
        dialog, is_mac() ? _("D’autres logiciels en dépendent. Les supprimer peut empêcher des logiciels, des "
                             "périphériques ou macOS de fonctionner.")
                         : _("D’autres logiciels en dépendent (pilotes, runtimes Visual C++ et .NET). Les supprimer "
                             "peut empêcher des jeux, des pilotes ou Windows de démarrer."));
    const char *buttons[] = {_("Annuler"), _("Afficher"), NULL};
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_choose(dialog, GTK_WINDOW(self), NULL, on_system_confirm, g_object_ref(self));
    g_object_unref(dialog);
    return TRUE;
}

/* ---------- Tailles et icônes en arrière-plan (F1.4, F1.5) ---------- */

typedef struct {
    KondoJobs *jobs;
    KondoItem *item;
    gint64 size;
    GBytes *pixels;
    int width, height;
    int phase_done; /* 1 : tailles en cache servies ; 2 : scan terminé */
} JobResult;

static void job_result_free(JobResult *r)
{
    jobs_unref(r->jobs);
    g_clear_object(&r->item);
    g_clear_pointer(&r->pixels, g_bytes_unref);
    g_free(r);
}

static gboolean deliver_size(gpointer data)
{
    JobResult *r = data;
    g_autoptr(KondoWindow) self = g_weak_ref_get(&r->jobs->window);
    if (self != NULL && !r->jobs->cancel) {
        if (r->item != NULL) {
            kondo_item_set_measured_size(r->item, r->size);
            schedule_refresh(self);
        }
        if (r->phase_done > 0) {
            if (self->sort_key == KD_SORT_SIZE) {
                gtk_sorter_changed(GTK_SORTER(self->sorter), GTK_SORTER_CHANGE_DIFFERENT);
            }
            gtk_filter_changed(GTK_FILTER(self->filter), GTK_FILTER_CHANGE_DIFFERENT);
            refresh_all(self);
            if (r->phase_done == 2) {
                g_object_set_data(G_OBJECT(self), "sizes-done", GINT_TO_POINTER(1));
            }
        }
    }
    job_result_free(r);
    return G_SOURCE_REMOVE;
}

static void post_size(KondoJobs *jobs, KondoItem *item, gint64 size, int phase_done)
{
    JobResult *r = g_new0(JobResult, 1);
    r->jobs = g_atomic_rc_box_acquire(jobs);
    r->item = item ? g_object_ref(item) : NULL;
    r->size = size;
    r->phase_done = phase_done;
    g_idle_add(deliver_size, r);
}

typedef struct {
    KondoJobs *jobs;
    GPtrArray *items; /* KondoItem* possédés */
} JobInput;

static void job_input_free(gpointer data)
{
    JobInput *in = data;
    jobs_unref(in->jobs);
    g_ptr_array_unref(in->items);
    g_free(in);
}

static void sizes_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
    (void)task;
    (void)source;
    (void)cancellable;
    JobInput *in = data;
    kd_db *db = NULL;
    if (kd_db_open_default(&db) != KD_OK) {
        g_warning("Base locale indisponible : %s", kd_last_error());
    }

    /* 1. Tailles déjà mesurées dont l'empreinte n'a pas changé. */
    g_autoptr(GPtrArray) todo = g_ptr_array_new();
    g_autoptr(GPtrArray) prints = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < in->items->len && !in->jobs->cancel; i++) {
        KondoItem *item = in->items->pdata[i];
        const kd_app *app = kondo_item_get_app(item);
        char fp[17];
        int64_t size;
        if (app->location == NULL || kd_app_fingerprint(app, fp) != KD_OK) {
            continue; /* pas de dossier connu : l'estimation reste affichée */
        }
        if (db != NULL && kd_db_size_get(db, app->id, fp, &size) == KD_OK) {
            post_size(in->jobs, item, size, 0);
        } else {
            g_ptr_array_add(todo, item);
            g_ptr_array_add(prints, g_strdup(fp));
        }
    }
    post_size(in->jobs, NULL, 0, 1);

    /* 2. Mesure réelle de tout le reste, sans suivre les liens. */
    for (guint i = 0; i < todo->len && !in->jobs->cancel; i++) {
        KondoItem *item = todo->pdata[i];
        const kd_app *app = kondo_item_get_app(item);
        int64_t size;
        if (kd_size_measure(app->location, &size, &in->jobs->cancel) != KD_OK) {
            continue;
        }
        if (db != NULL) {
            kd_db_size_put(db, app->id, prints->pdata[i], size);
        }
        post_size(in->jobs, item, size, 0);
    }
    post_size(in->jobs, NULL, 0, 2);
    kd_db_close(db);
}

static gboolean deliver_icon(gpointer data)
{
    JobResult *r = data;
    if (!r->jobs->cancel) {
        g_autoptr(GdkTexture) texture = gdk_memory_texture_new(
            r->width, r->height, GDK_MEMORY_R8G8B8A8_PREMULTIPLIED, r->pixels, (gsize)r->width * 4);
        kondo_item_set_icon(r->item, GDK_PAINTABLE(texture));
    }
    job_result_free(r);
    return G_SOURCE_REMOVE;
}

static void icons_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
    (void)task;
    (void)source;
    (void)cancellable;
    JobInput *in = data;
    for (guint i = 0; i < in->items->len && !in->jobs->cancel; i++) {
        KondoItem *item = in->items->pdata[i];
        kd_image img = {0};
        if (kd_app_icon(kondo_item_get_app(item), ICON_PIXELS, &img) != KD_OK) {
            continue;
        }
        JobResult *r = g_new0(JobResult, 1);
        r->jobs = g_atomic_rc_box_acquire(in->jobs);
        r->item = g_object_ref(item);
        r->width = img.width;
        r->height = img.height;
        r->pixels = g_bytes_new_take(img.rgba, (gsize)img.width * (gsize)img.height * 4);
        g_idle_add(deliver_icon, r);
    }
}

static void start_job(KondoWindow *self, GTaskThreadFunc func)
{
    JobInput *in = g_new0(JobInput, 1);
    in->jobs = g_atomic_rc_box_acquire(self->jobs);
    in->items = g_ptr_array_new_with_free_func(g_object_unref);
    guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
    for (guint i = 0; i < n; i++) {
        g_ptr_array_add(in->items, g_list_model_get_item(G_LIST_MODEL(self->store), i));
    }
    g_autoptr(GTask) task = g_task_new(NULL, NULL, NULL, NULL);
    g_task_set_task_data(task, in, job_input_free);
    g_task_run_in_thread(task, func);
}

/* ---------- Analyse des restes et revue (F2.4, F3) ---------- */

typedef struct {
    KondoJobs *jobs;
    KondoItem *item;
    gboolean quick;      /* profondeur Rapide (F3.5) */
    GStrv excluded_dirs; /* dossiers exclus (F3.4) */
    int publisher_data;  /* réglage de l'éditeur pour les données personnelles (F4.2) */
} AnalysisData;

static void analysis_data_free(gpointer data)
{
    AnalysisData *d = data;
    g_strfreev(d->excluded_dirs);
    jobs_unref(d->jobs);
    g_object_unref(d->item);
    g_free(d);
}

static void analysis_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
    (void)source;
    (void)cancellable;
    AnalysisData *d = data;
    kd_leftovers *leftovers = NULL;
    if (kd_leftovers_find(kondo_item_get_inventory(d->item), kondo_item_get_index(d->item), &leftovers,
                          &d->jobs->cancel) != KD_OK) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", kd_last_error());
        return;
    }
    kd_scan_options options = {d->quick, (const char *const *)d->excluded_dirs,
                               d->excluded_dirs ? g_strv_length(d->excluded_dirs) : 0};
    kd_leftovers_filter(leftovers, &options);
    g_task_return_pointer(task, leftovers, (GDestroyNotify)kd_leftovers_free);
}

static void on_analysis_done(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    (void)data;
    AnalysisData *d = g_task_get_task_data(G_TASK(result));
    g_autoptr(GError) error = NULL;
    kd_leftovers *leftovers = g_task_propagate_pointer(G_TASK(result), &error);
    if (d->jobs->cancel) {
        kd_leftovers_free(leftovers);
        return;
    }
    if (leftovers != NULL) {
        kondo_item_set_publisher_data(d->item, d->publisher_data);
        kondo_item_set_leftovers(d->item, leftovers);
    } else {
        kondo_item_set_analysis_failed(d->item, error ? error->message : "?");
    }
}

static void start_analysis(KondoWindow *self, KondoItem *item);

/* L'analyse démarre dès qu'un logiciel est coché, pour que la revue soit
 * prête quand on l'ouvre (F2.4). Lecture seule. */
static void on_item_selected_changed(KondoItem *item, GParamSpec *pspec, KondoWindow *self)
{
    (void)pspec;
    if (!kondo_item_get_selected(item) || kondo_item_get_analysis_state(item) != KONDO_ANALYSIS_NONE) {
        return;
    }
    start_analysis(self, item);
}

static void start_analysis(KondoWindow *self, KondoItem *item)
{
    kondo_item_set_analysis_running(item);
    AnalysisData *d = g_new0(AnalysisData, 1);
    d->jobs = g_atomic_rc_box_acquire(self->jobs);
    d->item = g_object_ref(item);
    d->quick = kondo_pref_int(self->db, KONDO_PREF_DEPTH, 0) == 1;
    g_autoptr(GPtrArray) dirs = kondo_pref_lines(self->db, KONDO_PREF_EXCLUDED_DIRS);
    d->excluded_dirs = g_new0(char *, dirs->len + 1);
    for (guint i = 0, n = 0; i < dirs->len; i++) {
        char **f = dirs->pdata[i];
        if (f[0] != NULL && *f[0] != '\0') {
            d->excluded_dirs[n++] = g_strdup(f[0]);
        }
    }
    d->publisher_data = kondo_pref_data_choice(self->db, kondo_item_get_app(item)->publisher);
    g_autoptr(GTask) task = g_task_new(NULL, NULL, on_analysis_done, NULL);
    g_task_set_task_data(task, d, analysis_data_free);
    g_task_run_in_thread(task, analysis_thread);
}

/* Ordre des écrans : chaque écran suivant glisse depuis la droite (F2.4). */
static int page_rank(const char *page)
{
    if (g_strcmp0(page, "list") == 0) {
        return 0;
    }
    if (g_strcmp0(page, "review") == 0 || g_strcmp0(page, "settings") == 0) {
        return 1;
    }
    return g_strcmp0(page, "simulation") == 0 ? 2 : 3;
}

static void show_page(KondoWindow *self, const char *page)
{
    gboolean forward = page_rank(page) >= page_rank(gtk_stack_get_visible_child_name(self->main_stack));
    gtk_stack_set_transition_type(self->main_stack, forward ? GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT
                                                            : GTK_STACK_TRANSITION_TYPE_SLIDE_RIGHT);
    gtk_stack_set_visible_child_name(self->main_stack, page);
    gtk_stack_set_visible_child_name(self->header_start_stack, page);
    gtk_stack_set_visible_child_name(self->header_center_stack, page);
    gtk_stack_set_visible_child_name(self->header_end_stack, page);
}

static void on_review_back(gpointer data)
{
    KondoWindow *self = data;
    show_page(self, "list");
    refresh_all(self);
}

static void on_review_remove(KondoItem *item, gpointer data)
{
    KondoWindow *self = data;
    kondo_item_set_selected(item, FALSE);
    kondo_review_remove_item(self->review, item);
    update_selection(self);
    if (kondo_review_get_n_items(self->review) == 0) {
        on_review_back(self);
    }
}

static int compare_by_size_desc(gconstpointer a, gconstpointer b)
{
    gint64 sa = kondo_item_get_size(*(KondoItem *const *)a);
    gint64 sb = kondo_item_get_size(*(KondoItem *const *)b);
    return (sa < sb) - (sa > sb);
}

static void on_open_review(KondoWindow *self)
{
    g_autoptr(GPtrArray) items = g_ptr_array_new_with_free_func(g_object_unref);
    guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
    for (guint i = 0; i < n; i++) {
        KondoItem *item = g_list_model_get_item(G_LIST_MODEL(self->store), i);
        if (kondo_item_get_selected(item)) {
            g_ptr_array_add(items, item);
        } else {
            g_object_unref(item);
        }
    }
    if (items->len == 0) {
        return;
    }
    g_ptr_array_sort(items, compare_by_size_desc);
    kondo_review_set_items(self->review, items);
    show_page(self, "review");
}

/* ---------- Simulation (F6, maquette 07) ---------- */

typedef struct {
    KondoJobs *jobs;
    GPtrArray *items;        /* KondoItem* possédés */
    kd_plan_input *inputs;
    bool **checked;
    size_t count;
    int timeout_min; /* délai maximal d'un désinstalleur (paramètres) */
} PlanJob;

static void plan_job_free(gpointer data)
{
    PlanJob *job = data;
    for (size_t i = 0; i < job->count; i++) {
        g_free(job->checked[i]);
    }
    g_free(job->checked);
    g_free(job->inputs);
    g_ptr_array_unref(job->items);
    jobs_unref(job->jobs);
    g_free(job);
}

static void plan_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
    (void)source;
    (void)cancellable;
    PlanJob *job = data;
    kd_plan *plan = NULL;
    const kd_inventory *inv = kondo_item_get_inventory(job->items->pdata[0]);
    if (kd_plan_build(inv, job->inputs, job->count, &plan) != KD_OK) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", kd_last_error());
        return;
    }
    for (size_t i = 0; i < plan->count; i++) {
        if (plan->ops[i].kind == KD_OP_RUN_UNINSTALLER) {
            plan->ops[i].timeout_min = job->timeout_min;
        }
    }
    g_task_return_pointer(task, plan, (GDestroyNotify)kd_plan_free);
}

/* Construit le plan du lot en arrière-plan (signatures vérifiées), à partir
 * des cases cochées dans la revue. */
static void build_plan_async(KondoWindow *self, GAsyncReadyCallback done)
{
    GPtrArray *items = kondo_review_get_items(self->review);
    PlanJob *job = g_new0(PlanJob, 1);
    job->jobs = g_atomic_rc_box_acquire(self->jobs);
    job->items = g_ptr_array_new_with_free_func(g_object_unref);
    job->count = items->len;
    job->inputs = g_new0(kd_plan_input, items->len);
    job->checked = g_new0(bool *, items->len);
    job->timeout_min = CLAMP(kondo_pref_int(self->db, KONDO_PREF_TIMEOUT, 10), 1, 24 * 60);
    for (guint i = 0; i < items->len; i++) {
        KondoItem *item = items->pdata[i];
        g_ptr_array_add(job->items, g_object_ref(item));
        const kd_leftovers *l = kondo_item_get_leftovers(item);
        job->inputs[i].app = kondo_item_get_index(item);
        job->inputs[i].leftovers = l;
        if (l != NULL) {
            job->checked[i] = g_new0(bool, l->count ? l->count : 1);
            for (size_t j = 0; j < l->count; j++) {
                job->checked[i][j] = kondo_item_get_checked(item, (guint)j);
            }
            job->inputs[i].checked = job->checked[i];
        }
    }
    g_autoptr(GTask) task = g_task_new(NULL, NULL, done, self);
    g_task_set_task_data(task, job, plan_job_free);
    g_task_run_in_thread(task, plan_thread);
}

static void on_simulation_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    KondoWindow *self = data;
    PlanJob *job = g_task_get_task_data(G_TASK(result));
    g_autoptr(GError) error = NULL;
    kd_plan *plan = g_task_propagate_pointer(G_TASK(result), &error);
    if (job->jobs->cancel) {
        kd_plan_free(plan);
        return;
    }
    if (plan == NULL) {
        g_warning("Simulation impossible : %s", error ? error->message : "?");
        return;
    }
    kondo_simulation_set_plan(self->simulation, plan, job->items);
    show_page(self, "simulation");
}

static void on_review_simulate(gpointer data)
{
    KondoWindow *self = data;
    if (kondo_review_is_ready(self->review)) {
        build_plan_async(self, on_simulation_ready);
    }
}

static void on_simulation_back(gpointer data)
{
    show_page(KONDO_WINDOW(data), "review");
}

/* ---------- Suppression (F4, maquettes 03 à 05) ---------- */

static void on_uninstall_plan_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    KondoWindow *self = data;
    PlanJob *job = g_task_get_task_data(G_TASK(result));
    g_autoptr(GError) error = NULL;
    kd_plan *plan = g_task_propagate_pointer(G_TASK(result), &error);
    if (job->jobs->cancel || plan == NULL) {
        if (plan == NULL && error != NULL) {
            g_warning("Plan impossible : %s", error->message);
        }
        kd_plan_free(plan);
        return;
    }
    kondo_run_confirm(self->run, GTK_WINDOW(self), plan, job->items);
}

static void on_start_uninstall(gpointer data)
{
    KondoWindow *self = data;
    if (kondo_review_is_ready(self->review) && !kondo_run_is_busy(self->run)) {
        build_plan_async(self, on_uninstall_plan_ready);
    }
}

static void on_run_started(gpointer data)
{
    show_page(KONDO_WINDOW(data), "progress");
}

static void reload_inventory(KondoWindow *self);

/* Ticket refermé : retour à la liste, inventaire relu (les logiciels
 * désinstallés disparaissent). */
static void on_run_finished(gpointer data)
{
    KondoWindow *self = data;
    show_page(self, "list");
    reload_inventory(self);
}

/* ---------- Paramètres (F8.5) ---------- */

/* Réglages qui touchent la liste : tri et composants système. */
static void apply_list_prefs(KondoWindow *self)
{
    int key = kondo_pref_int(self->db, KONDO_PREF_SORT, KD_SORT_SIZE);
    if (key < KD_SORT_NAME || key > KD_SORT_LAST_USED) {
        key = KD_SORT_SIZE;
    }
    if ((kd_sort_key)key != self->sort_key) {
        apply_sort(self, (kd_sort_key)key, default_descending((kd_sort_key)key));
    }
    /* Logiciels exclus : décochés, et leur case devient inactive (F3.4). */
    g_hash_table_remove_all(self->excluded_apps);
    g_autoptr(GPtrArray) apps = kondo_pref_lines(self->db, KONDO_PREF_EXCLUDED_APPS);
    for (guint i = 0; i < apps->len; i++) {
        char **f = apps->pdata[i];
        if (f[0] != NULL) {
            g_hash_table_add(self->excluded_apps, g_strdup(f[0]));
        }
    }
    guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->store), i);
        if (is_excluded(self, it) && kondo_item_get_selected(it)) {
            kondo_item_set_selected(it, FALSE);
        }
    }
    /* Les lignes affichées sont reliées de nouveau, cases comprises. */
    GtkSelectionModel *model = gtk_list_view_get_model(self->list_view);
    if (model != NULL) {
        g_object_ref(model);
        gtk_list_view_set_model(self->list_view, NULL);
        gtk_list_view_set_model(self->list_view, model);
        g_object_unref(model);
    }
    update_selection(self);

    /* Profondeur ou dossiers exclus changés : les logiciels cochés sont
     * analysés de nouveau. Le réglage par éditeur est mis à jour partout. */
    g_autoptr(GPtrArray) dirs = kondo_pref_lines(self->db, KONDO_PREF_EXCLUDED_DIRS);
    GString *sig = g_string_new(NULL);
    g_string_append_printf(sig, "%d", kondo_pref_int(self->db, KONDO_PREF_DEPTH, 0));
    for (guint i = 0; i < dirs->len; i++) {
        g_string_append_printf(sig, "\n%s", ((char **)dirs->pdata[i])[0]);
    }
    gboolean rescan = self->scan_signature != NULL && g_strcmp0(self->scan_signature, sig->str) != 0;
    g_free(self->scan_signature);
    self->scan_signature = g_string_free(sig, FALSE);
    for (guint i = 0; i < n; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->store), i);
        kondo_item_set_publisher_data(it, kondo_pref_data_choice(self->db, kondo_item_get_app(it)->publisher));
        KondoAnalysisState st = kondo_item_get_analysis_state(it);
        if (rescan && kondo_item_get_selected(it) && (st == KONDO_ANALYSIS_DONE || st == KONDO_ANALYSIS_FAILED)) {
            start_analysis(self, it);
        }
    }

    gboolean show = kondo_pref_int(self->db, KONDO_PREF_SHOW_SYSTEM, 0) != 0;
    if (show != self->show_system) {
        self->show_system = show;
        self->syncing = TRUE;
        gtk_switch_set_state(self->system_switch, show);
        gtk_switch_set_active(self->system_switch, show);
        self->syncing = FALSE;
        filter_changed(self);
    }
}

static void on_settings_back(gpointer data)
{
    KondoWindow *self = data;
    show_page(self, "list");
    refresh_all(self);
}

static void on_settings_changed(gpointer data)
{
    apply_list_prefs(KONDO_WINDOW(data));
}

static void on_preferences(GSimpleAction *action, GVariant *param, gpointer data)
{
    (void)action;
    (void)param;
    KondoWindow *self = data;
    /* Depuis la liste seulement : pas en pleine revue ni pendant un lot. */
    if (g_strcmp0(gtk_stack_get_visible_child_name(self->main_stack), "list") != 0) {
        return;
    }
    kondo_settings_refresh(self->settings);
    show_page(self, "settings");
}

static gboolean on_escape(GtkWidget *widget, GVariant *args, gpointer data)
{
    (void)args;
    (void)data;
    KondoWindow *self = KONDO_WINDOW(widget);
    const char *page = gtk_stack_get_visible_child_name(self->main_stack);
    if (g_strcmp0(page, "simulation") == 0) {
        on_simulation_back(self);
        return TRUE;
    }
    if (g_strcmp0(page, "review") == 0) {
        on_review_back(self);
        return TRUE;
    }
    if (g_strcmp0(page, "settings") == 0) {
        show_page(self, "list");
        return TRUE;
    }
    return FALSE;
}

/* ---------- Inventaire (F1.1) ---------- */

static void inventory_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
    (void)source;
    (void)data;
    (void)cancellable;
    kd_inventory *inv = NULL;
    if (kd_inventory_load(&inv) != KD_OK) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", kd_last_error());
        return;
    }
    g_task_return_pointer(task, inv, (GDestroyNotify)kd_inventory_free);
}

static void demo_select(KondoWindow *self)
{
    /* Pour les captures de développement : coche les N premiers logiciels affichés. */
    /* KONDO_DEMO_APPS="CLion,Android Studio" : coche ces logiciels par leur nom. */
    const char *names = g_getenv("KONDO_DEMO_APPS");
    if (names != NULL) {
        g_auto(GStrv) wanted = g_strsplit(names, ",", -1);
        guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
        for (guint i = 0; i < n; i++) {
            g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->store), i);
            if (g_strv_contains((const char *const *)wanted, kondo_item_get_app(it)->name)) {
                kondo_item_set_selected(it, TRUE);
            }
        }
        return;
    }
    const char *env = g_getenv("KONDO_DEMO_SELECT");
    guint count = env ? (guint)g_ascii_strtoull(env, NULL, 10) : 0;
    guint shown = g_list_model_get_n_items(G_LIST_MODEL(self->sorted));
    for (guint i = 0; i < count && i < shown; i++) {
        g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->sorted), i);
        kondo_item_set_selected(it, TRUE);
    }
}

static void on_inventory_loaded(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    KondoJobs *jobs = data;
    g_autoptr(GError) error = NULL;
    kd_inventory *inv = g_task_propagate_pointer(G_TASK(result), &error);
    g_autoptr(KondoWindow) self = g_weak_ref_get(&jobs->window);
    jobs_unref(jobs);
    if (self == NULL) {
        kd_inventory_free(inv);
        return;
    }
    self->loaded = TRUE;
    if (inv == NULL) {
        g_autofree char *text = g_strdup_printf(_("Kondo n’a pas pu lire la liste des logiciels : %s"),
                                                error ? error->message : "?");
        gtk_label_set_label(self->empty_label, text);
        gtk_stack_set_visible_child_name(self->list_stack, "empty");
        return;
    }

    KondoInventory *shared = kondo_inventory_new(inv);
    for (size_t i = 0; i < inv->count; i++) {
        g_autoptr(KondoItem) item = kondo_item_new(shared, &inv->apps[i]);
        g_signal_connect_object(item, "notify::selected", G_CALLBACK(on_item_selected_changed), self, 0);
        g_list_store_append(self->store, item);
    }
    kondo_inventory_unref(shared);

    demo_select(self);
    refresh_all(self);
    start_job(self, sizes_thread);
    start_job(self, icons_thread);
}

static void reload_inventory(KondoWindow *self)
{
    g_list_store_remove_all(self->store);
    self->loaded = FALSE;
    g_object_set_data(G_OBJECT(self), "sizes-done", NULL);
    g_autoptr(GPtrArray) none = g_ptr_array_new();
    kondo_review_set_items(self->review, none);
    refresh_all(self);
    g_autoptr(GTask) task = g_task_new(NULL, NULL, on_inventory_loaded, g_atomic_rc_box_acquire(self->jobs));
    g_task_run_in_thread(task, inventory_thread);
}

/* ---------- Fenêtre : taille mémorisée, largeur, capture ---------- */

static void save_setting_int(KondoWindow *self, const char *key, int value)
{
    char buf[32];
    g_snprintf(buf, sizeof buf, "%d", value);
    if (self->db != NULL && kd_db_setting_set(self->db, key, buf) != KD_OK) {
        g_warning("%s", kd_last_error());
    }
}

static int load_setting_int(KondoWindow *self, const char *key, int fallback)
{
    char *value = NULL;
    if (self->db == NULL || kd_db_setting_get(self->db, key, &value) != KD_OK) {
        return fallback;
    }
    int n = atoi(value);
    free(value);
    return n;
}

static gboolean on_close_request(GtkWindow *window)
{
    KondoWindow *self = KONDO_WINDOW(window);
    /* Pas de fermeture en plein lot : le fichier d'étapes le permettrait,
     * mais la reprise arrive dans une tranche suivante. */
    if (self->run != NULL && kondo_run_is_busy(self->run)) {
        GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", _("Une désinstallation est en cours"));
        gtk_alert_dialog_set_detail(dialog, _("Utilise « Arrêter après ce logiciel » : Kondo termine proprement le "
                                              "logiciel en cours, puis tu pourras fermer."));
        gtk_alert_dialog_show(dialog, window);
        g_object_unref(dialog);
        return TRUE;
    }
    int width, height;
    gtk_window_get_default_size(window, &width, &height);
    save_setting_int(self, "window.width", width);
    save_setting_int(self, "window.height", height);
    save_setting_int(self, "window.maximized", gtk_window_is_maximized(window));
    return FALSE;
}

/* Mode développement : KONDO_SCREENSHOT=chemin.png enregistre une capture puis quitte. */
static gboolean take_screenshot(gpointer data)
{
    KondoWindow *self = data;
    if (g_object_get_data(G_OBJECT(self), "sizes-done") == NULL) {
        return G_SOURCE_CONTINUE;
    }
    /* KONDO_DEMO_SETTINGS=1 : ouvre les paramètres ; KONDO_DEMO_SCROLL fait défiler. */
    if (g_getenv("KONDO_DEMO_SETTINGS") != NULL) {
        int waited = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(self), "settings-wait"));
        if (waited == 0) {
            on_preferences(NULL, NULL, self);
        }
        const char *scroll = g_getenv("KONDO_DEMO_SCROLL");
        if (scroll != NULL && waited == 2) {
            GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(
                GTK_SCROLLED_WINDOW(kondo_settings_get_content(self->settings)));
            gtk_adjustment_set_value(adj, g_ascii_strtod(scroll, NULL));
        }
        if (waited < 4) {
            g_object_set_data(G_OBJECT(self), "settings-wait", GINT_TO_POINTER(waited + 1));
            return G_SOURCE_CONTINUE;
        }
    }
    /* KONDO_DEMO_REVIEW=1 : ouvre la revue une fois les analyses terminées. */
    if (g_getenv("KONDO_DEMO_REVIEW") != NULL) {
        guint n = g_list_model_get_n_items(G_LIST_MODEL(self->store));
        for (guint i = 0; i < n; i++) {
            g_autoptr(KondoItem) it = g_list_model_get_item(G_LIST_MODEL(self->store), i);
            KondoAnalysisState st = kondo_item_get_analysis_state(it);
            if (kondo_item_get_selected(it) && (st == KONDO_ANALYSIS_NONE || st == KONDO_ANALYSIS_RUNNING)) {
                return G_SOURCE_CONTINUE;
            }
        }
        int waited = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(self), "review-wait"));
        if (g_strcmp0(gtk_stack_get_visible_child_name(self->main_stack), "list") == 0) {
            on_open_review(self);
        }
        /* KONDO_DEMO_SCROLL=600 : fait défiler la revue avant la capture. */
        const char *scroll = g_getenv("KONDO_DEMO_SCROLL");
        if (scroll != NULL && waited == 2) {
            GtkWidget *scroller = gtk_widget_get_first_child(kondo_review_get_content(self->review));
            GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroller));
            gtk_adjustment_set_value(adj, g_ascii_strtod(scroll, NULL));
        }
        /* KONDO_DEMO_PROGRESS=1 (ou =ticket) : progression simulée, rien n'est exécuté. */
        const char *progress = g_getenv("KONDO_DEMO_PROGRESS");
        if (progress != NULL && waited == 1) {
            kondo_run_demo(self->run, kondo_review_get_items(self->review), g_strcmp0(progress, "ticket") == 0);
            show_page(self, "progress");
        }
        /* KONDO_DEMO_CONFIRM=1 : affiche la confirmation (ne supprime rien :
         * seule l'utilisatrice ou l'utilisateur peut cliquer sur « Tout supprimer »). */
        if (g_getenv("KONDO_DEMO_CONFIRM") != NULL) {
            if (waited == 1) {
                on_start_uninstall(self);
            }
            if (waited < 4) {
                g_object_set_data(G_OBJECT(self), "review-wait", GINT_TO_POINTER(waited + 1));
                return G_SOURCE_CONTINUE;
            }
        }
        /* KONDO_DEMO_SIMULATE=1 : ouvre ensuite la simulation. */
        if (g_getenv("KONDO_DEMO_SIMULATE") != NULL) {
            const char *page = gtk_stack_get_visible_child_name(self->main_stack);
            if (waited == 1 && g_strcmp0(page, "review") == 0) {
                on_review_simulate(self);
            }
            if (waited >= 1 && g_strcmp0(page, "simulation") != 0) {
                g_object_set_data(G_OBJECT(self), "review-wait", GINT_TO_POINTER(2));
                return G_SOURCE_CONTINUE;
            }
        }
        if (waited < 3) { /* laisse la transition se terminer */
            g_object_set_data(G_OBJECT(self), "review-wait", GINT_TO_POINTER(waited + 1));
            return G_SOURCE_CONTINUE;
        }
    }
    const char *path = g_getenv("KONDO_SCREENSHOT");
    int w = gtk_widget_get_width(GTK_WIDGET(self));
    int h = gtk_widget_get_height(GTK_WIDGET(self));
    g_autoptr(GdkPaintable) paintable = gtk_widget_paintable_new(GTK_WIDGET(self));
    GtkSnapshot *snapshot = gtk_snapshot_new();
    gdk_paintable_snapshot(paintable, snapshot, w, h);
    g_autoptr(GskRenderNode) node = gtk_snapshot_free_to_node(snapshot);
    if (node != NULL) {
        GskRenderer *renderer = gtk_native_get_renderer(GTK_NATIVE(self));
        g_autoptr(GdkTexture) texture = gsk_renderer_render_texture(renderer, node, &GRAPHENE_RECT_INIT(0, 0, w, h));
        gdk_texture_save_to_png(texture, path);
    }
    gtk_window_destroy(GTK_WINDOW(self));
    return G_SOURCE_REMOVE;
}

/* ---------- GObject ---------- */

static void kondo_window_dispose(GObject *object)
{
    KondoWindow *self = KONDO_WINDOW(object);
    if (self->jobs != NULL) {
        self->jobs->cancel = 1;
        jobs_unref(self->jobs);
        self->jobs = NULL;
    }
    g_clear_handle_id(&self->refresh_source, g_source_remove);
    g_clear_pointer(&self->review, kondo_review_free);
    g_clear_pointer(&self->simulation, kondo_simulation_free);
    g_clear_pointer(&self->run, kondo_run_free);
    g_clear_pointer(&self->settings, kondo_settings_free);
    /* GtkWindow détache lui-même ses enfants, barre de titre comprise. */
    G_OBJECT_CLASS(kondo_window_parent_class)->dispose(object);
}

static void kondo_window_finalize(GObject *object)
{
    KondoWindow *self = KONDO_WINDOW(object);
    g_clear_object(&self->sorted);
    g_clear_object(&self->filtered);
    g_clear_object(&self->store);
    g_clear_pointer(&self->excluded_apps, g_hash_table_unref);
    g_free(self->scan_signature);
    g_free(self->query);
    G_OBJECT_CLASS(kondo_window_parent_class)->finalize(object);
}

static void kondo_window_class_init(KondoWindowClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);
    object_class->dispose = kondo_window_dispose;
    object_class->finalize = kondo_window_finalize;


    gtk_widget_class_set_template_from_resource(widget_class, "/io/github/riyuatarashi/Kondo/ui/window.ui");
#define BIND(name) gtk_widget_class_bind_template_child(widget_class, KondoWindow, name)
    BIND(header);
    BIND(shortcut_label);
    BIND(search_text);
    BIND(nav_list);
    BIND(nav_all);
    BIND(nav_source);
    BIND(source_label);
    BIND(count_all);
    BIND(count_source);
    BIND(title_label);
    BIND(summary_label);
    BIND(chip_all);
    BIND(chip_big);
    BIND(chip_all_count);
    BIND(chip_big_count);
    BIND(system_switch);
    BIND(sort_dropdown);
    BIND(list_header);
    BIND(select_all);
    BIND(list_stack);
    BIND(list_view);
    BIND(empty_label);
    BIND(selection_revealer);
    BIND(selection_label);
    BIND(uninstall_label);
    BIND(version_label);
    BIND(main_stack);
    BIND(root_overlay);
    BIND(root_box);
    BIND(header_start_stack);
    BIND(header_center_stack);
    BIND(header_end_stack);
#undef BIND
    gtk_widget_class_bind_template_callback(widget_class, on_search_changed);
    gtk_widget_class_bind_template_callback(widget_class, on_chip_toggled);
    gtk_widget_class_bind_template_callback(widget_class, on_nav_selected);
    gtk_widget_class_bind_template_callback(widget_class, on_select_all_toggled);
    gtk_widget_class_bind_template_callback(widget_class, on_unselect_all);
    gtk_widget_class_bind_template_callback(widget_class, on_system_state_set);
    gtk_widget_class_bind_template_callback(widget_class, on_sort_dropdown_changed);
    gtk_widget_class_bind_template_callback(widget_class, on_open_review);
}

static gboolean focus_search(GtkWidget *widget, GVariant *args, gpointer data)
{
    (void)args;
    (void)data;
    gtk_widget_grab_focus(GTK_WIDGET(KONDO_WINDOW(widget)->search_text));
    return TRUE;
}

static void kondo_window_init(KondoWindow *self)
{
    gtk_widget_init_template(GTK_WIDGET(self));
    gtk_widget_set_size_request(GTK_WIDGET(self), MIN_WIDTH, MIN_HEIGHT);
    self->jobs = jobs_new(self);

    /* Boutons de fenêtre à gauche sur Mac, à droite sous Windows (ADR-020). */
    gtk_header_bar_set_decoration_layout(self->header, is_mac() ? "close,minimize,maximize:"
                                                                : ":minimize,maximize,close");
#ifdef __APPLE__
    /* Vrais boutons de fenêtre de macOS (style Liquid Glass depuis macOS 26). */
    gtk_header_bar_set_use_native_controls(self->header, TRUE);
    gtk_widget_add_css_class(GTK_WIDGET(self), "mac");
#endif
    gtk_label_set_label(self->shortcut_label, is_mac() ? "⌘ K" : "Ctrl K");
    gtk_label_set_label(self->source_label, is_mac() ? _("Installés sur ce Mac") : _("Installés sur Windows"));
    gtk_label_set_label(self->version_label, "v" KONDO_VERSION);

    /* Paramètres : roue dentée et Cmd , (Ctrl , sous Windows). */
    GSimpleAction *preferences = g_simple_action_new("preferences", NULL);
    g_signal_connect(preferences, "activate", G_CALLBACK(on_preferences), self);
    g_action_map_add_action(G_ACTION_MAP(self), G_ACTION(preferences));
    g_object_unref(preferences);

    /* Ctrl K sous Windows, Cmd K sous macOS : aller à la recherche (F8.4). */
    GtkEventController *shortcuts = gtk_shortcut_controller_new();
    gtk_shortcut_controller_set_scope(GTK_SHORTCUT_CONTROLLER(shortcuts), GTK_SHORTCUT_SCOPE_GLOBAL);
    gtk_shortcut_controller_add_shortcut(
        GTK_SHORTCUT_CONTROLLER(shortcuts),
        gtk_shortcut_new(gtk_shortcut_trigger_parse_string("<Primary>k"), gtk_callback_action_new(focus_search, NULL, NULL)));
    gtk_widget_add_controller(GTK_WIDGET(self), shortcuts);

    self->excluded_apps = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    /* Modèle : magasin → filtre → tri → vue. */
    self->store = g_list_store_new(KONDO_TYPE_ITEM);
    self->filter = gtk_custom_filter_new(filter_func, self, NULL);
    self->filtered = gtk_filter_list_model_new(G_LIST_MODEL(g_object_ref(self->store)), GTK_FILTER(self->filter));
    self->sorter = gtk_custom_sorter_new(sort_func, self, NULL);
    self->sorted = gtk_sort_list_model_new(G_LIST_MODEL(g_object_ref(self->filtered)), GTK_SORTER(self->sorter));

    GtkListItemFactory *factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(setup_row), self);
    g_signal_connect(factory, "bind", G_CALLBACK(bind_row), self);
    g_signal_connect(factory, "unbind", G_CALLBACK(unbind_row), self);
    gtk_list_view_set_factory(self->list_view, factory);
    g_object_unref(factory);
    GtkNoSelection *selection = gtk_no_selection_new(G_LIST_MODEL(g_object_ref(self->sorted)));
    gtk_list_view_set_model(self->list_view, GTK_SELECTION_MODEL(selection));
    g_object_unref(selection);
    g_signal_connect(self->list_view, "activate", G_CALLBACK(on_row_activated), self);

    build_header(self);
    gtk_list_box_select_row(self->nav_list, self->nav_all);

    /* Écran de revue (maquette 02) et ses deux parties de barre de titre. */
    self->review = kondo_review_new(on_review_remove, on_review_back, on_review_simulate, on_start_uninstall, self);
    gtk_stack_add_named(self->main_stack, kondo_review_get_content(self->review), "review");
    gtk_stack_add_named(self->header_start_stack, kondo_review_get_header_start(self->review), "review");
    gtk_stack_add_named(self->header_center_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "review");
    gtk_stack_add_named(self->header_end_stack, kondo_review_get_header_end(self->review), "review");

    /* Écran de simulation (maquette 07). */
    self->simulation = kondo_simulation_new(on_simulation_back, on_start_uninstall, self);
    gtk_stack_add_named(self->main_stack, kondo_simulation_get_content(self->simulation), "simulation");
    gtk_stack_add_named(self->header_start_stack, kondo_simulation_get_header_start(self->simulation), "simulation");
    gtk_stack_add_named(self->header_center_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "simulation");
    gtk_stack_add_named(self->header_end_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "simulation");

    /* Exécution d'un lot : confirmation, progression, ticket (maquettes 03 à 05). */
    self->run = kondo_run_new(on_run_started, on_run_finished, self, self->root_overlay, self->root_box);
    gtk_stack_add_named(self->main_stack, kondo_run_get_content(self->run), "progress");
    gtk_stack_add_named(self->header_start_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "progress");
    gtk_stack_add_named(self->header_center_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "progress");
    gtk_stack_add_named(self->header_end_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "progress");
    gtk_shortcut_controller_add_shortcut(
        GTK_SHORTCUT_CONTROLLER(shortcuts),
        gtk_shortcut_new(gtk_keyval_trigger_new(GDK_KEY_Escape, 0), gtk_callback_action_new(on_escape, NULL, NULL)));
    apply_sort(self, KD_SORT_SIZE, TRUE);

    g_signal_connect(self, "close-request", G_CALLBACK(on_close_request), NULL);
    update_view(self);
}

KondoWindow *kondo_window_new(GtkApplication *app, kd_db *db)
{
    KondoWindow *self = g_object_new(KONDO_TYPE_WINDOW, "application", app, NULL);
    self->db = db;

    /* Écran des paramètres (maquette 08) ; le menu de secours arrive avec F7.3. */
    self->settings = kondo_settings_new(db, G_LIST_MODEL(self->store), on_settings_back, on_settings_changed, NULL, self);
    gtk_stack_add_named(self->main_stack, kondo_settings_get_content(self->settings), "settings");
    gtk_stack_add_named(self->header_start_stack, kondo_settings_get_header_start(self->settings), "settings");
    gtk_stack_add_named(self->header_center_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "settings");
    gtk_stack_add_named(self->header_end_stack, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), "settings");
    apply_list_prefs(self);

    /* Taille mémorisée, jamais sous la taille minimale. */
    gtk_window_set_default_size(GTK_WINDOW(self), MAX(load_setting_int(self, "window.width", MIN_WIDTH), MIN_WIDTH),
                                MAX(load_setting_int(self, "window.height", MIN_HEIGHT), MIN_HEIGHT));
    if (load_setting_int(self, "window.maximized", 0)) {
        gtk_window_maximize(GTK_WINDOW(self));
    }

    g_autoptr(GTask) task = g_task_new(NULL, NULL, on_inventory_loaded, g_atomic_rc_box_acquire(self->jobs));
    g_task_run_in_thread(task, inventory_thread);

    if (g_getenv("KONDO_SCREENSHOT") != NULL) {
        g_timeout_add(500, take_screenshot, self);
    }
    return self;
}
