// SPDX-License-Identifier: GPL-3.0-only
// Exécution d'un lot (F4, F5.5, F7.2, ADR-030) : revérification des
// opérations, sauvegardes, puis exécution par la couche système.
#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- Revérification (ADR-030) ---------- */

struct kd_validator {
    const kd_inventory *inv;
    kd_leftovers **cache; /* analyse par logiciel, calculée à la demande */
    bool *done;
};

kd_status kd_validator_new(const kd_inventory *inv, kd_validator **out)
{
    if (inv == NULL || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    kd_validator *v = calloc(1, sizeof *v);
    size_t n = inv->count ? inv->count : 1;
    if (v != NULL) {
        v->inv = inv;
        v->cache = calloc(n, sizeof *v->cache);
        v->done = calloc(n, sizeof *v->done);
    }
    if (v == NULL || v->cache == NULL || v->done == NULL) {
        kd_validator_free(v);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    *out = v;
    return KD_OK;
}

void kd_validator_free(kd_validator *v)
{
    if (v == NULL) {
        return;
    }
    for (size_t i = 0; v->cache != NULL && i < v->inv->count; i++) {
        kd_leftovers_free(v->cache[i]);
    }
    free(v->cache);
    free(v->done);
    free(v);
}

static bool same(const char *a, const char *b)
{
    return a != NULL && b != NULL && strcmp(a, b) == 0;
}

size_t kd_validator_check(kd_validator *v, const kd_op *op, const volatile int *cancel)
{
    const size_t refused = (size_t)-1;
    if (v == NULL || op == NULL || op->app_id == NULL || op->target == NULL) {
        return refused;
    }
    size_t index = refused;
    for (size_t i = 0; i < v->inv->count; i++) {
        if (same(v->inv->apps[i].id, op->app_id)) {
            index = i;
            break;
        }
    }
    if (index == refused) {
        kd_fail(KD_ERR_REFUSED, "logiciel inconnu : %s", op->app_id);
        return refused;
    }
    const kd_app *app = &v->inv->apps[index];
    switch (op->kind) {
    case KD_OP_QUIT_APP:
    case KD_OP_REMOVE_DOCK:
        if (same(op->target, app->location)) {
            return index;
        }
        break;
    case KD_OP_RUN_UNINSTALLER:
        if (same(op->target, app->uninstaller)) {
            return index;
        }
        break;
    default:
        if (!v->done[index]) {
            v->done[index] = true;
            if (kd_leftovers_find(v->inv, index, &v->cache[index], cancel) != KD_OK) {
                v->cache[index] = NULL;
            }
        }
        for (size_t i = 0; v->cache[index] != NULL && i < v->cache[index]->count; i++) {
            const kd_leftover *l = &v->cache[index]->items[i];
            if (same(l->location, op->target) && kd_op_kind_for(l) == op->kind) {
                return index;
            }
        }
        break;
    }
    kd_fail(KD_ERR_REFUSED, "opération refusée : %s n'appartient pas à %s", op->target, app->name);
    return refused;
}

/* ---------- Sauvegardes (F7.2, ADR-028) ---------- */

/* Nom de fichier de sauvegarde tiré de la cible : « HKCU_Software_Editeur.reg ». */
static char *backup_file(const char *dir, const char *target, const char *ext)
{
    char name[200];
    size_t o = 0;
    for (const char *p = target; *p && o + 1 < sizeof name; p++) {
        char c = *p;
        name[o++] = (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
                     c == '|' || c == ' ')
                        ? '_'
                        : c;
    }
    name[o] = '\0';
    size_t n = strlen(dir) + strlen(name) + strlen(ext) + 3;
    char *path = malloc(n);
    if (path != NULL) {
        snprintf(path, n, "%s%c%s%s", dir, KD_SEP, name, ext);
    }
    return path;
}

static bool ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

kd_status kd_op_backup(const kd_op *op, const char *backup_dir)
{
    if (op == NULL || backup_dir == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    char *file = NULL;
    kd_status st = KD_OK;
    switch (op->kind) {
    case KD_OP_DELETE_REGKEY:
        file = backup_file(backup_dir, op->target, ".reg");
        st = file ? kd_sys_backup_regkey(op->target, file) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        break;
    case KD_OP_DELETE_SERVICE:
        file = backup_file(backup_dir, op->target, ".service.reg");
        st = file ? kd_sys_backup_service(op->target, file) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        break;
    case KD_OP_DELETE_TASK:
        file = backup_file(backup_dir, op->target, ".task.xml");
        st = file ? kd_sys_backup_task(op->target, file) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        break;
    case KD_OP_DELETE_LAUNCHD:
        file = backup_file(backup_dir, op->target, "");
        st = file ? kd_sys_copy_file(op->target, file) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        break;
    case KD_OP_REMOVE_DOCK:
        st = kd_sys_backup_dock(backup_dir);
        break;
    case KD_OP_DELETE_PATH:
        /* Préférences macOS (ADR-028) : petites, réapplicables. */
        if (ends_with(op->target, ".plist") && op->size >= 0 && op->size < 16 * 1024 * 1024) {
            file = backup_file(backup_dir, op->target, "");
            st = file ? kd_sys_copy_file(op->target, file) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        }
        break;
    default:
        break;
    }
    free(file);
    return st;
}

/* ---------- Exécution ---------- */

kd_status kd_op_execute(const kd_op *op, const kd_app *app, kd_report_fn report, void *user,
                        const volatile int *cancel)
{
    if (op == NULL || op->target == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    if (cancel != NULL && *cancel) {
        return kd_fail(KD_ERR_CANCELLED, "lot arrêté");
    }
    kd_status st;
    const char *action = "deleted";
    switch (op->kind) {
    case KD_OP_QUIT_APP:
        st = kd_sys_quit_app(op->target, op->detail);
        action = "quit";
        break;
    case KD_OP_RUN_UNINSTALLER:
        if (report != NULL) {
            report(op, "launched", op->target, 0, user);
        }
        st = kd_sys_run_uninstaller(app, op->target, op->needs_admin, op->timeout_min, cancel);
        action = "uninstalled";
        break;
    case KD_OP_DELETE_PATH:
        if (!kd_sys_path_exists(op->target)) {
            st = KD_OK;
            action = "absent";
        } else {
            st = kd_sys_delete_path(op->target, op, report, user, cancel);
        }
        break;
    case KD_OP_DELETE_REGKEY:
        st = kd_sys_delete_regkey(op->target);
        break;
    case KD_OP_DELETE_SERVICE:
        st = kd_sys_delete_service(op->target);
        action = "stopped-deleted";
        break;
    case KD_OP_DELETE_TASK:
        st = kd_sys_delete_task(op->target);
        break;
    case KD_OP_DELETE_LAUNCHD:
        st = kd_sys_delete_launchd(op->target);
        action = "stopped-deleted";
        break;
    case KD_OP_REMOVE_DOCK:
        st = kd_sys_remove_dock(op->target);
        break;
    case KD_OP_FORGET_RECEIPT:
        st = kd_sys_forget_receipt(op->target);
        break;
    default:
        st = kd_fail(KD_ERR_INVALID, "opération inconnue");
    }
    if (st == KD_OK && report != NULL) {
        report(op, action, op->target, 0, user);
    }
    return st;
}

kd_status kd_app_force_quit(const char *location)
{
    if (location == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    return kd_sys_force_quit(location);
}

void kd_harden_process(void)
{
    kd_sys_harden();
}

kd_status kd_end_action_run(kd_end_action action)
{
    if (action == KD_END_NOTHING || action == KD_END_QUIT) {
        return KD_OK;
    }
    return kd_sys_end_action(action);
}
