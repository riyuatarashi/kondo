// SPDX-License-Identifier: GPL-3.0-only
// Mise en forme française des tailles et des dates.
#pragma once

#include <glib.h>

/* Base des tailles : celle du système, pour coller à l'Explorateur et au Finder
 * (1024 sous Windows, 1000 sous macOS). */
gint64 kondo_size_base(void);

/* « 40,2 Go », « 850 Mo », « 12 Ko ». À libérer avec g_free. */
char *kondo_format_size(gint64 bytes);

/* « aujourd’hui », « hier », « il y a 3 semaines »… ; `when` en secondes Unix. */
char *kondo_format_relative(gint64 when, gint64 now);

/* « 1 janv. 2026 ». */
char *kondo_format_date(gint64 when);

/* Chemin raccourci pour l'affichage : « ~/Library/… », « %AppData%\… ». */
char *kondo_shorten_path(const char *path);

/* « 1 846 », avec une espace fine insécable entre les milliers. */
char *kondo_format_count(gint64 n);
