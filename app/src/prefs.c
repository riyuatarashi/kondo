// SPDX-License-Identifier: GPL-3.0-only
// Réglages de l'utilisateur (F8.5), rangés dans la base SQLite locale.
#include "prefs.h"

#include <stdlib.h>

int kondo_pref_int(kd_db *db, const char *key, int fallback)
{
    char *value = NULL;
    if (db == NULL || kd_db_setting_get(db, key, &value) != KD_OK || value == NULL) {
        return fallback;
    }
    char *end = NULL;
    long n = strtol(value, &end, 10);
    gboolean ok = end != value;
    free(value);
    return ok ? (int)n : fallback;
}

void kondo_pref_set_int(kd_db *db, const char *key, int value)
{
    char buf[32];
    g_snprintf(buf, sizeof buf, "%d", value);
    if (db != NULL && kd_db_setting_set(db, key, buf) != KD_OK) {
        g_warning("%s", kd_last_error());
    }
}

GPtrArray *kondo_pref_lines(kd_db *db, const char *key)
{
    GPtrArray *lines = g_ptr_array_new_with_free_func((GDestroyNotify)g_strfreev);
    char *value = NULL;
    if (db == NULL || kd_db_setting_get(db, key, &value) != KD_OK || value == NULL) {
        return lines;
    }
    g_auto(GStrv) rows = g_strsplit(value, "\n", -1);
    free(value);
    for (char **r = rows; *r != NULL; r++) {
        if (**r != '\0') {
            g_ptr_array_add(lines, g_strsplit(*r, "\t", -1));
        }
    }
    return lines;
}

void kondo_pref_set_lines(kd_db *db, const char *key, GPtrArray *lines)
{
    GString *text = g_string_new(NULL);
    for (guint i = 0; i < lines->len; i++) {
        g_autofree char *line = g_strjoinv("\t", lines->pdata[i]);
        g_string_append(text, line);
        g_string_append_c(text, '\n');
    }
    if (db != NULL && kd_db_setting_set(db, key, text->str) != KD_OK) {
        g_warning("%s", kd_last_error());
    }
    g_string_free(text, TRUE);
}

KondoDataChoice kondo_pref_data_choice(kd_db *db, const char *publisher)
{
    if (publisher != NULL && *publisher != '\0') {
        g_autoptr(GPtrArray) lines = kondo_pref_lines(db, KONDO_PREF_DATA_EXCEPTIONS);
        for (guint i = 0; i < lines->len; i++) {
            char **f = lines->pdata[i];
            if (f[0] != NULL && f[1] != NULL && g_strcmp0(f[0], publisher) == 0) {
                int c = atoi(f[1]);
                return c >= KONDO_DATA_KEEP && c <= KONDO_DATA_ASK ? (KondoDataChoice)c : KONDO_DATA_KEEP;
            }
        }
    }
    return kondo_pref_int(db, KONDO_PREF_DATA_DEFAULT, KONDO_DATA_KEEP) == KONDO_DATA_DELETE ? KONDO_DATA_DELETE
                                                                                            : KONDO_DATA_KEEP;
}
