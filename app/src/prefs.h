// SPDX-License-Identifier: GPL-3.0-only
// Réglages de l'utilisateur (F8.5), rangés dans la base SQLite locale.
#pragma once

#include <glib.h>
#include <kondo/kondo.h>

G_BEGIN_DECLS

/* Clés des réglages et valeurs par défaut. */
#define KONDO_PREF_SORT "list.sort"                   /* kd_sort_key ; KD_SORT_SIZE */
#define KONDO_PREF_SHOW_SYSTEM "list.show_system"     /* 0 ou 1 ; 0 */
#define KONDO_PREF_DEPTH "scan.depth"                 /* 0 approfondi, 1 rapide ; 0 */
#define KONDO_PREF_TIMEOUT "run.timeout_min"          /* minutes ; 10 */
#define KONDO_PREF_END_ACTION "run.end_action"        /* kd_end_action ; KD_END_NOTHING */
#define KONDO_PREF_DATA_DEFAULT "data.default"        /* KondoDataChoice ; garder */
#define KONDO_PREF_DATA_EXCEPTIONS "data.exceptions"  /* lignes « éditeur\tchoix » */
#define KONDO_PREF_EXCLUDED_DIRS "exclude.folders"    /* lignes « chemin » */
#define KONDO_PREF_EXCLUDED_APPS "exclude.apps"       /* lignes « identifiant\tnom\téditeur » */
#define KONDO_PREF_JOURNAL_COMPRESS "journal.compress_h" /* heures d'utilisation ; 40 */
#define KONDO_PREF_JOURNAL_DELETE "journal.delete_h"     /* heures d'utilisation ; 150 */

/* Données personnelles après une désinstallation (F4.2). */
typedef enum {
    KONDO_DATA_KEEP,
    KONDO_DATA_DELETE,
    KONDO_DATA_ASK, /* exceptions seulement : la question est posée pendant la revue */
} KondoDataChoice;

int kondo_pref_int(kd_db *db, const char *key, int fallback);
void kondo_pref_set_int(kd_db *db, const char *key, int value);

/* Réglage fait de lignes, chaque ligne de champs séparés par des tabulations.
 * Renvoie un tableau de GStrv (jamais NULL). */
GPtrArray *kondo_pref_lines(kd_db *db, const char *key);
void kondo_pref_set_lines(kd_db *db, const char *key, GPtrArray *lines);

/* Choix pour les données personnelles d'un logiciel de cet éditeur :
 * l'exception de l'éditeur, sinon le réglage par défaut. */
KondoDataChoice kondo_pref_data_choice(kd_db *db, const char *publisher);

G_END_DECLS
