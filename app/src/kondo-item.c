// SPDX-License-Identifier: GPL-3.0-only
#include "kondo-item.h"

struct _KondoInventory {
    kd_inventory *inv;
};

static void inventory_clear(gpointer data)
{
    KondoInventory *self = data;
    kd_inventory_free(self->inv);
}

KondoInventory *kondo_inventory_new(kd_inventory *inv)
{
    KondoInventory *self = g_atomic_rc_box_new0(KondoInventory);
    self->inv = inv;
    return self;
}

KondoInventory *kondo_inventory_ref(KondoInventory *self)
{
    return g_atomic_rc_box_acquire(self);
}

void kondo_inventory_unref(KondoInventory *self)
{
    g_atomic_rc_box_release_full(self, inventory_clear);
}

const kd_inventory *kondo_inventory_get(KondoInventory *self)
{
    return self->inv;
}

struct _KondoItem {
    GObject parent_instance;
    KondoInventory *inventory;
    const kd_app *app;
    gint64 measured_size;
    gboolean selected;
    GdkPaintable *icon;
    KondoAnalysisState analysis;
    kd_leftovers *leftovers;
    GArray *checked; /* gboolean par reste */
    char *analysis_error;
    KondoPersonalChoice personal;
    int publisher_data;
};

G_DEFINE_FINAL_TYPE(KondoItem, kondo_item, G_TYPE_OBJECT)

enum { PROP_0, PROP_SIZE, PROP_SELECTED, PROP_ICON, PROP_ANALYSIS, N_PROPS };
static GParamSpec *props[N_PROPS];

static void kondo_item_get_property(GObject *object, guint id, GValue *value, GParamSpec *pspec)
{
    KondoItem *self = KONDO_ITEM(object);
    switch (id) {
    case PROP_SIZE:
        g_value_set_int64(value, kondo_item_get_size(self));
        break;
    case PROP_SELECTED:
        g_value_set_boolean(value, self->selected);
        break;
    case PROP_ICON:
        g_value_set_object(value, self->icon);
        break;
    case PROP_ANALYSIS:
        g_value_set_int(value, (int)self->analysis);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, pspec);
    }
}

static void kondo_item_set_property(GObject *object, guint id, const GValue *value, GParamSpec *pspec)
{
    KondoItem *self = KONDO_ITEM(object);
    switch (id) {
    case PROP_SELECTED:
        kondo_item_set_selected(self, g_value_get_boolean(value));
        break;
    case PROP_ICON:
        kondo_item_set_icon(self, g_value_get_object(value));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, pspec);
    }
}

static void kondo_item_finalize(GObject *object)
{
    KondoItem *self = KONDO_ITEM(object);
    g_clear_object(&self->icon);
    kd_leftovers_free(self->leftovers);
    g_clear_pointer(&self->checked, g_array_unref);
    g_free(self->analysis_error);
    kondo_inventory_unref(self->inventory);
    G_OBJECT_CLASS(kondo_item_parent_class)->finalize(object);
}

static void kondo_item_class_init(KondoItemClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);
    object_class->get_property = kondo_item_get_property;
    object_class->set_property = kondo_item_set_property;
    object_class->finalize = kondo_item_finalize;

    props[PROP_SIZE] = g_param_spec_int64("size", NULL, NULL, -1, G_MAXINT64, -1,
                                          G_PARAM_READABLE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY);
    props[PROP_SELECTED] = g_param_spec_boolean("selected", NULL, NULL, FALSE,
                                                G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY);
    props[PROP_ICON] = g_param_spec_object("icon", NULL, NULL, GDK_TYPE_PAINTABLE,
                                           G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY);
    props[PROP_ANALYSIS] = g_param_spec_int("analysis", NULL, NULL, KONDO_ANALYSIS_NONE, KONDO_ANALYSIS_FAILED,
                                            KONDO_ANALYSIS_NONE,
                                            G_PARAM_READABLE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY);
    g_object_class_install_properties(object_class, N_PROPS, props);
}

static void kondo_item_init(KondoItem *self)
{
    self->measured_size = -1;
}

KondoItem *kondo_item_new(KondoInventory *inventory, const kd_app *app)
{
    KondoItem *self = g_object_new(KONDO_TYPE_ITEM, NULL);
    self->inventory = kondo_inventory_ref(inventory);
    self->app = app;
    return self;
}

const kd_app *kondo_item_get_app(KondoItem *self)
{
    return self->app;
}

gint64 kondo_item_get_size(KondoItem *self)
{
    return self->measured_size >= 0 ? self->measured_size : self->app->declared_size;
}

gboolean kondo_item_is_estimate(KondoItem *self)
{
    return self->measured_size < 0;
}

void kondo_item_set_measured_size(KondoItem *self, gint64 size)
{
    if (self->measured_size != size) {
        self->measured_size = size;
        g_object_notify_by_pspec(G_OBJECT(self), props[PROP_SIZE]);
    }
}

gboolean kondo_item_get_selected(KondoItem *self)
{
    return self->selected;
}

void kondo_item_set_selected(KondoItem *self, gboolean selected)
{
    selected = !!selected;
    if (self->selected != selected) {
        self->selected = selected;
        g_object_notify_by_pspec(G_OBJECT(self), props[PROP_SELECTED]);
    }
}

GdkPaintable *kondo_item_get_icon(KondoItem *self)
{
    return self->icon;
}

void kondo_item_set_icon(KondoItem *self, GdkPaintable *icon)
{
    if (g_set_object(&self->icon, icon)) {
        g_object_notify_by_pspec(G_OBJECT(self), props[PROP_ICON]);
    }
}

/* ---------- Analyse des restes ---------- */

const kd_inventory *kondo_item_get_inventory(KondoItem *self)
{
    return kondo_inventory_get(self->inventory);
}

size_t kondo_item_get_index(KondoItem *self)
{
    return (size_t)(self->app - kondo_inventory_get(self->inventory)->apps);
}

KondoAnalysisState kondo_item_get_analysis_state(KondoItem *self)
{
    return self->analysis;
}

static void set_analysis(KondoItem *self, KondoAnalysisState state)
{
    self->analysis = state;
    g_object_notify_by_pspec(G_OBJECT(self), props[PROP_ANALYSIS]);
}

void kondo_item_set_analysis_running(KondoItem *self)
{
    set_analysis(self, KONDO_ANALYSIS_RUNNING);
}

void kondo_item_set_leftovers(KondoItem *self, kd_leftovers *leftovers)
{
    kd_leftovers_free(self->leftovers);
    g_clear_pointer(&self->checked, g_array_unref);
    self->leftovers = leftovers;
    self->checked = g_array_sized_new(FALSE, TRUE, sizeof(gboolean), (guint)leftovers->count);
    for (size_t i = 0; i < leftovers->count; i++) {
        const kd_leftover *l = &leftovers->items[i];
        gboolean on = l->confidence != KD_CONFIDENCE_UNCERTAIN && !l->personal;
        g_array_append_val(self->checked, on);
    }
    set_analysis(self, KONDO_ANALYSIS_DONE);
}

void kondo_item_set_analysis_failed(KondoItem *self, const char *message)
{
    g_free(self->analysis_error);
    self->analysis_error = g_strdup(message);
    set_analysis(self, KONDO_ANALYSIS_FAILED);
}

const char *kondo_item_get_analysis_error(KondoItem *self)
{
    return self->analysis_error;
}

const kd_leftovers *kondo_item_get_leftovers(KondoItem *self)
{
    return self->leftovers;
}

gboolean kondo_item_get_checked(KondoItem *self, guint index)
{
    return self->checked != NULL && index < self->checked->len && g_array_index(self->checked, gboolean, index);
}

void kondo_item_set_checked(KondoItem *self, guint index, gboolean checked)
{
    if (self->checked != NULL && index < self->checked->len) {
        g_array_index(self->checked, gboolean, index) = !!checked;
    }
}

gboolean kondo_item_has_personal(KondoItem *self)
{
    for (size_t i = 0; self->leftovers != NULL && i < self->leftovers->count; i++) {
        if (self->leftovers->items[i].personal) {
            return TRUE;
        }
    }
    return FALSE;
}

KondoPersonalChoice kondo_item_get_personal_choice(KondoItem *self)
{
    return self->personal;
}

void kondo_item_set_personal_choice(KondoItem *self, KondoPersonalChoice choice)
{
    self->personal = choice;
}

int kondo_item_get_publisher_data(KondoItem *self)
{
    return self->publisher_data;
}

void kondo_item_set_publisher_data(KondoItem *self, int choice)
{
    self->publisher_data = choice;
}
