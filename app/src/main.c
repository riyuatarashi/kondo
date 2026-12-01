// SPDX-License-Identifier: GPL-3.0-only
// Point d'entrée de l'application Kondo.
#include <glib/gi18n.h>
#include <gtk/gtk.h>
#include <locale.h>
#include <glib/gstdio.h>
#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "kondo-window.h"
#include "kondo/kondo.h"

#ifdef __APPLE__
#include <CoreText/CoreText.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

#define RESOURCE_BASE "/io/github/riyuatarashi/Kondo"

static const char *const font_files[] = {
    "Inter-Regular.ttf",
    "Inter-Medium.ttf",
    "Inter-SemiBold.ttf",
};

/* Enregistre une police auprès du système, pour ce processus seulement. */
static gboolean register_font_with_system(const char *path)
{
#ifdef __APPLE__
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    gboolean ok = url != NULL && CTFontManagerRegisterFontsForURL(url, kCTFontManagerScopeProcess, NULL);
    if (url != NULL) {
        CFRelease(url);
    }
    return ok;
#elif defined(_WIN32)
    wchar_t *w = g_utf8_to_utf16(path, -1, NULL, NULL, NULL);
    gboolean ok = w != NULL && AddFontResourceExW(w, FR_PRIVATE, 0) > 0;
    g_free(w);
    return ok;
#else
    (void)path;
    return FALSE;
#endif
}

/* Polices embarquées (ADR-020) : copiées depuis les ressources vers le dossier
 * de données, puis chargées sans être installées dans le système. */
static void load_fonts(void)
{
    char *dir = NULL;
    if (kd_data_dir(&dir) != KD_OK) {
        g_warning("Polices non chargées : %s", kd_last_error());
        return;
    }
    g_autofree char *fonts_dir = g_build_filename(dir, "fonts", NULL);
    free(dir);
    g_mkdir_with_parents(fonts_dir, 0700);

    PangoFontMap *map = pango_cairo_font_map_get_default();
    for (size_t i = 0; i < G_N_ELEMENTS(font_files); i++) {
        g_autofree char *resource = g_strconcat(RESOURCE_BASE "/fonts/", font_files[i], NULL);
        g_autoptr(GBytes) bytes = g_resources_lookup_data(resource, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
        if (bytes == NULL) {
            continue;
        }
        g_autofree char *path = g_build_filename(fonts_dir, font_files[i], NULL);
        gsize size = 0;
        const void *data = g_bytes_get_data(bytes, &size);
        GStatBuf st;
        if (g_stat(path, &st) != 0 || (gsize)st.st_size != size) {
            g_file_set_contents(path, data, (gssize)size, NULL);
        }
        g_autoptr(GError) error = NULL;
        if (!pango_font_map_add_font_file(map, path, &error) && !register_font_with_system(path)) {
            g_warning("Police %s non chargée : %s", font_files[i], error ? error->message : "?");
        }
    }
}

static void load_css(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_resource(provider, RESOURCE_BASE "/style/kondo.css");
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(provider),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static void on_activate(GtkApplication *app, gpointer data)
{
    kd_db *db = data;
    GtkWindow *window = gtk_application_get_active_window(app);
    if (window == NULL) {
        window = GTK_WINDOW(kondo_window_new(app, db));
    }
    gtk_window_present(window);
}

static void on_startup(GtkApplication *app, gpointer data)
{
    (void)app;
    (void)data;
    load_fonts();
    load_css();
}

int main(int argc, char *argv[])
{
    setlocale(LC_ALL, "");
    bindtextdomain(GETTEXT_PACKAGE, KONDO_LOCALEDIR);
    bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
    textdomain(GETTEXT_PACKAGE);

    kd_db *db = NULL;
    if (kd_db_open_default(&db) != KD_OK) {
        g_warning("Base locale indisponible, les réglages ne seront pas mémorisés : %s", kd_last_error());
    }

    GtkApplication *app = gtk_application_new("io.github.riyuatarashi.Kondo", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "startup", G_CALLBACK(on_startup), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), db);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    kd_db_close(db);
    return status;
}
