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

/* Inter en fichiers statiques : CoreText (macOS) ne transmet pas à Pango les
 * graisses d'une police variable. */
static const char *const font_files[] = {
    "Inter-Regular.ttf",
    "Inter-Medium.ttf",
    "Inter-SemiBold.ttf",
    "JetBrainsMono-Regular.ttf", /* ticket de caisse (F7.1) */
    "JetBrainsMono-Medium.ttf",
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
#ifdef __APPLE__
        /* Pango passe par CoreText, qui n'accepte pas l'ajout direct d'une
         * police : on l'enregistre auprès de CoreText, avant que GTK ne
         * lise la liste des polices (sinon elle reste invisible). */
        if (!register_font_with_system(path)) {
            g_warning("Police %s non chargée", font_files[i]);
        }
#else
        g_autoptr(GError) error = NULL;
        if (!pango_font_map_add_font_file(pango_cairo_font_map_get_default(), path, &error) &&
            !register_font_with_system(path)) {
            g_warning("Police %s non chargée : %s", font_files[i], error ? error->message : "?");
        }
#endif
    }
}

#ifdef __APPLE__
/* Messages connus du module macOS de GTK (synchronisation avec les écrans),
 * sans effet sur Kondo et impossibles à corriger de notre côté. Masqués
 * sauf avec KONDO_DEBUG=1 ; tout autre message reste affiché. */
static const char *const known_gdk_noise[] = {
    "gdk_frame_timings_presented() called on skipped frame",
    "Duplicate call to gdk_frame_timings_presented()",
    "gdk_display_link_source_pause: assertion",
};

static GLogWriterOutput log_writer(GLogLevelFlags level, const GLogField *fields, gsize n_fields, gpointer data)
{
    const char *domain = NULL;
    const char *message = NULL;
    for (gsize i = 0; i < n_fields; i++) {
        if (g_strcmp0(fields[i].key, "GLIB_DOMAIN") == 0) {
            domain = fields[i].value;
        } else if (g_strcmp0(fields[i].key, "MESSAGE") == 0) {
            message = fields[i].value;
        }
    }
    if (g_strcmp0(domain, "Gdk") == 0 && message != NULL) {
        for (size_t i = 0; i < G_N_ELEMENTS(known_gdk_noise); i++) {
            if (strstr(message, known_gdk_noise[i]) != NULL) {
                return G_LOG_WRITER_HANDLED;
            }
        }
    }
    return g_log_writer_default(level, fields, n_fields, data);
}
#endif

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
    (void)data;
    load_css();
    const char *preferences[] = {"<Primary>comma", NULL};
    gtk_application_set_accels_for_action(app, "win.preferences", preferences);
}

int main(int argc, char *argv[])
{
    setlocale(LC_ALL, "");
    bindtextdomain(GETTEXT_PACKAGE, KONDO_LOCALEDIR);
    bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
    textdomain(GETTEXT_PACKAGE);

#ifdef __APPLE__
    if (g_strcmp0(g_getenv("KONDO_DEBUG"), "1") != 0) {
        g_log_set_writer_func(log_writer, NULL, NULL);
    }
#endif

    /* Avant toute création de fenêtre : voir load_fonts. */
    load_fonts();

    /* Mode capture : KONDO_DEMO_DB=chemin utilise une base de démonstration
     * plutôt que les réglages de l'utilisateur. */
    kd_db *db = NULL;
    const char *demo_db = g_getenv("KONDO_SCREENSHOT") ? g_getenv("KONDO_DEMO_DB") : NULL;
    if ((demo_db != NULL ? kd_db_open(demo_db, &db) : kd_db_open_default(&db)) != KD_OK) {
        g_warning("Base locale indisponible, les réglages ne seront pas mémorisés : %s", kd_last_error());
    }

    /* En mode capture (développement), une instance indépendante de celle
     * éventuellement déjà ouverte. */
    GApplicationFlags flags = g_getenv("KONDO_SCREENSHOT") ? G_APPLICATION_NON_UNIQUE : G_APPLICATION_DEFAULT_FLAGS;
    GtkApplication *app = gtk_application_new("io.github.riyuatarashi.Kondo", flags);
    g_signal_connect(app, "startup", G_CALLBACK(on_startup), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), db);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    kd_db_close(db);
    return status;
}
