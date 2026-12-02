// SPDX-License-Identifier: GPL-3.0-only
// Base SQLite unique (ADR-011), dans le dossier de données (ADR-024).
#include "internal.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct kd_db {
    sqlite3 *conn;
};

/* Migrations successives ; l'indice + 1 est la version du schéma. */
static const char *const migrations[] = {
    "CREATE TABLE size_cache ("
    "  app_id TEXT PRIMARY KEY,"
    "  fingerprint TEXT NOT NULL,"
    "  size INTEGER NOT NULL,"
    "  measured_at INTEGER NOT NULL"
    ");"
    "CREATE TABLE setting ("
    "  key TEXT PRIMARY KEY,"
    "  value TEXT NOT NULL"
    ");",
    /* 2 : lots, fichier d'étapes (ADR-003) et journal technique (F7.2). */
    "CREATE TABLE batch ("
    "  id INTEGER PRIMARY KEY,"
    "  started_at INTEGER NOT NULL,"
    "  ended_at INTEGER,"
    "  status TEXT NOT NULL,"
    "  freed INTEGER NOT NULL DEFAULT 0"
    ");"
    "CREATE TABLE step ("
    "  id INTEGER PRIMARY KEY,"
    "  batch_id INTEGER NOT NULL REFERENCES batch(id),"
    "  seq INTEGER NOT NULL,"
    "  op TEXT NOT NULL,"
    "  state TEXT NOT NULL,"
    "  message TEXT,"
    "  updated_at INTEGER NOT NULL"
    ");"
    "CREATE TABLE log_entry ("
    "  id INTEGER PRIMARY KEY,"
    "  batch_id INTEGER NOT NULL REFERENCES batch(id),"
    "  at INTEGER NOT NULL,"
    "  app TEXT,"
    "  action TEXT NOT NULL,"
    "  location TEXT,"
    "  size INTEGER,"
    "  result TEXT"
    ");",
};

static kd_status db_error(kd_db *db, const char *what)
{
    return kd_fail(KD_ERR_DB, "%s : %s", what, sqlite3_errmsg(db->conn));
}

static kd_status migrate(kd_db *db)
{
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, "PRAGMA user_version", -1, &stmt, NULL) != SQLITE_OK) {
        return db_error(db, "lecture de la version du schéma");
    }
    int version = sqlite3_step(stmt) == SQLITE_ROW ? sqlite3_column_int(stmt, 0) : 0;
    sqlite3_finalize(stmt);

    int target = (int)(sizeof migrations / sizeof migrations[0]);
    for (int v = version; v < target; v++) {
        char *err = NULL;
        char sql[64];
        snprintf(sql, sizeof sql, "PRAGMA user_version = %d", v + 1);
        if (sqlite3_exec(db->conn, "BEGIN", NULL, NULL, &err) != SQLITE_OK ||
            sqlite3_exec(db->conn, migrations[v], NULL, NULL, &err) != SQLITE_OK ||
            sqlite3_exec(db->conn, sql, NULL, NULL, &err) != SQLITE_OK ||
            sqlite3_exec(db->conn, "COMMIT", NULL, NULL, &err) != SQLITE_OK) {
            kd_status st = kd_fail(KD_ERR_DB, "migration %d : %s", v + 1, err ? err : "?");
            sqlite3_free(err);
            sqlite3_exec(db->conn, "ROLLBACK", NULL, NULL, NULL);
            return st;
        }
    }
    return KD_OK;
}

kd_status kd_db_open(const char *path, kd_db **out)
{
    if (path == NULL || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    kd_db *db = calloc(1, sizeof *db);
    if (db == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    if (sqlite3_open_v2(path, &db->conn, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                        NULL) != SQLITE_OK) {
        kd_status st = kd_fail(KD_ERR_DB, "ouverture de %s : %s", path,
                               db->conn ? sqlite3_errmsg(db->conn) : "?");
        sqlite3_close(db->conn);
        free(db);
        return st;
    }
    sqlite3_busy_timeout(db->conn, 2000);
    /* WAL : résiste aux coupures de courant et laisse lire pendant une écriture. */
    sqlite3_exec(db->conn, "PRAGMA journal_mode = WAL; PRAGMA synchronous = NORMAL;", NULL, NULL, NULL);

    kd_status st = migrate(db);
    if (st != KD_OK) {
        kd_db_close(db);
        return st;
    }
    *out = db;
    return KD_OK;
}

kd_status kd_db_open_default(kd_db **out)
{
    char *dir = NULL;
    kd_status st = kd_sys_data_dir(&dir);
    if (st != KD_OK) {
        return st;
    }
    size_t n = strlen(dir) + 16;
    char *path = malloc(n);
    if (path == NULL) {
        free(dir);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
#ifdef _WIN32
    snprintf(path, n, "%s\\kondo.db", dir);
#else
    snprintf(path, n, "%s/kondo.db", dir);
#endif
    free(dir);
    st = kd_db_open(path, out);
    free(path);
    return st;
}

void kd_db_close(kd_db *db)
{
    if (db != NULL) {
        sqlite3_close(db->conn);
        free(db);
    }
}

kd_status kd_db_size_get(kd_db *db, const char *app_id, const char *fingerprint, int64_t *out)
{
    if (db == NULL || app_id == NULL || fingerprint == NULL || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, "SELECT fingerprint, size FROM size_cache WHERE app_id = ?", -1, &stmt,
                           NULL) != SQLITE_OK) {
        return db_error(db, "lecture du cache des tailles");
    }
    sqlite3_bind_text(stmt, 1, app_id, -1, SQLITE_TRANSIENT);
    kd_status st = kd_fail(KD_ERR_NOT_FOUND, "taille absente du cache");
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *fp = (const char *)sqlite3_column_text(stmt, 0);
        if (fp != NULL && strcmp(fp, fingerprint) == 0) {
            *out = sqlite3_column_int64(stmt, 1);
            st = KD_OK;
        }
    }
    sqlite3_finalize(stmt);
    return st;
}

kd_status kd_db_size_put(kd_db *db, const char *app_id, const char *fingerprint, int64_t size)
{
    if (db == NULL || app_id == NULL || fingerprint == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn,
                           "INSERT INTO size_cache (app_id, fingerprint, size, measured_at)"
                           " VALUES (?, ?, ?, strftime('%s', 'now'))"
                           " ON CONFLICT (app_id) DO UPDATE SET fingerprint = excluded.fingerprint,"
                           " size = excluded.size, measured_at = excluded.measured_at",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return db_error(db, "écriture du cache des tailles");
    }
    sqlite3_bind_text(stmt, 1, app_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, fingerprint, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, size);
    kd_status st = sqlite3_step(stmt) == SQLITE_DONE ? KD_OK : db_error(db, "écriture du cache des tailles");
    sqlite3_finalize(stmt);
    return st;
}

kd_status kd_db_setting_get(kd_db *db, const char *key, char **out)
{
    if (db == NULL || key == NULL || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, "SELECT value FROM setting WHERE key = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return db_error(db, "lecture d'un paramètre");
    }
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    kd_status st = kd_fail(KD_ERR_NOT_FOUND, "paramètre absent : %s", key);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        *out = kd_strdup((const char *)sqlite3_column_text(stmt, 0));
        st = *out ? KD_OK : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    sqlite3_finalize(stmt);
    return st;
}

kd_status kd_db_setting_set(kd_db *db, const char *key, const char *value)
{
    if (db == NULL || key == NULL || value == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn,
                           "INSERT INTO setting (key, value) VALUES (?, ?)"
                           " ON CONFLICT (key) DO UPDATE SET value = excluded.value",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return db_error(db, "écriture d'un paramètre");
    }
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, value, -1, SQLITE_TRANSIENT);
    kd_status st = sqlite3_step(stmt) == SQLITE_DONE ? KD_OK : db_error(db, "écriture d'un paramètre");
    sqlite3_finalize(stmt);
    return st;
}

/* ---------- Lots, étapes et journal (ADR-003, F7.2) ---------- */

static kd_status exec_bound(kd_db *db, const char *sql, const char *what, int64_t *last_id, int n, const char **texts,
                            const int64_t *numbers, const bool *is_text)
{
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return db_error(db, what);
    }
    for (int i = 0; i < n; i++) {
        if (is_text[i]) {
            if (texts[i] != NULL) {
                sqlite3_bind_text(stmt, i + 1, texts[i], -1, SQLITE_TRANSIENT);
            } else {
                sqlite3_bind_null(stmt, i + 1);
            }
        } else {
            sqlite3_bind_int64(stmt, i + 1, numbers[i]);
        }
    }
    kd_status st = sqlite3_step(stmt) == SQLITE_DONE ? KD_OK : db_error(db, what);
    sqlite3_finalize(stmt);
    if (st == KD_OK && last_id != NULL) {
        *last_id = sqlite3_last_insert_rowid(db->conn);
    }
    return st;
}

kd_status kd_db_batch_begin(kd_db *db, int64_t *batch_id)
{
    if (db == NULL || batch_id == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    return exec_bound(db, "INSERT INTO batch (started_at, status) VALUES (strftime('%s', 'now'), 'running')",
                      "début du lot", batch_id, 0, NULL, NULL, NULL);
}

kd_status kd_db_batch_end(kd_db *db, int64_t batch_id, const char *status, int64_t freed)
{
    if (db == NULL || status == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    const char *texts[3] = {status, NULL, NULL};
    int64_t numbers[3] = {0, freed, batch_id};
    bool is_text[3] = {true, false, false};
    return exec_bound(db, "UPDATE batch SET ended_at = strftime('%s', 'now'), status = ?, freed = ? WHERE id = ?",
                      "fin du lot", NULL, 3, texts, numbers, is_text);
}

kd_status kd_db_step_begin(kd_db *db, int64_t batch_id, size_t seq, const kd_op *op, int64_t *step_id)
{
    if (db == NULL || op == NULL || step_id == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    kd_plan one = {(kd_op *)op, 1};
    char *line = kd_plan_serialize(&one);
    if (line == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    const char *texts[3] = {NULL, NULL, line};
    int64_t numbers[3] = {batch_id, (int64_t)seq, 0};
    bool is_text[3] = {false, false, true};
    kd_status st = exec_bound(db,
                              "INSERT INTO step (batch_id, seq, op, state, updated_at)"
                              " VALUES (?, ?, ?, 'pending', strftime('%s', 'now'))",
                              "fichier d'étapes", step_id, 3, texts, numbers, is_text);
    free(line);
    return st;
}

kd_status kd_db_step_end(kd_db *db, int64_t step_id, const char *state, const char *message)
{
    if (db == NULL || state == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    const char *texts[3] = {state, message, NULL};
    int64_t numbers[3] = {0, 0, step_id};
    bool is_text[3] = {true, true, false};
    return exec_bound(db, "UPDATE step SET state = ?, message = ?, updated_at = strftime('%s', 'now') WHERE id = ?",
                      "fichier d'étapes", NULL, 3, texts, numbers, is_text);
}

kd_status kd_db_log(kd_db *db, int64_t batch_id, const char *app, const char *action, const char *location,
                    int64_t size, const char *result)
{
    if (db == NULL || action == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    const char *texts[6] = {NULL, app, action, location, NULL, result};
    int64_t numbers[6] = {batch_id, 0, 0, 0, size, 0};
    bool is_text[6] = {false, true, true, true, false, true};
    return exec_bound(db,
                      "INSERT INTO log_entry (batch_id, at, app, action, location, size, result)"
                      " VALUES (?, strftime('%s', 'now'), ?, ?, ?, ?, ?)",
                      "journal", NULL, 6, texts, numbers, is_text);
}

kd_status kd_batch_dir(int64_t batch_id, char **out)
{
    char *data = NULL;
    kd_status st = kd_sys_data_dir(&data);
    if (st != KD_OK) {
        return st;
    }
    size_t n = strlen(data) + 64;
    char *journals = malloc(n), *dir = malloc(n);
    if (journals == NULL || dir == NULL) {
        free(data);
        free(journals);
        free(dir);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
#ifdef _WIN32
    snprintf(journals, n, "%s\\journaux", data);
    snprintf(dir, n, "%s\\lot-%lld", journals, (long long)batch_id);
#else
    snprintf(journals, n, "%s/journaux", data);
    snprintf(dir, n, "%s/lot-%lld", journals, (long long)batch_id);
#endif
    free(data);
    st = kd_sys_make_dir(journals);
    if (st == KD_OK) {
        st = kd_sys_make_dir(dir);
    }
    free(journals);
    if (st != KD_OK) {
        free(dir);
        return st;
    }
    *out = dir;
    return KD_OK;
}
