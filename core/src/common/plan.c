// SPDX-License-Identifier: GPL-3.0-only
// Plan d'un lot (F4, F6, ADR-030) : liste ordonnée d'opérations, commune à la
// simulation et à la suppression, transmise telle quelle au processus
// administrateur pour les opérations qui demandent les droits.
#include "internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void kd_plan_free(kd_plan *plan)
{
    if (plan == NULL) {
        return;
    }
    for (size_t i = 0; i < plan->count; i++) {
        free(plan->ops[i].target);
        free(plan->ops[i].detail);
        free(plan->ops[i].app_id);
    }
    free(plan->ops);
    free(plan);
}

static kd_status push(kd_plan *plan, size_t *cap, const kd_op *op)
{
    if (op->app_id == NULL) {
        free(op->target);
        free(op->detail);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    if (plan->count == *cap) {
        size_t n = *cap ? *cap * 2 : 64;
        kd_op *ops = realloc(plan->ops, n * sizeof *ops);
        if (ops == NULL) {
            return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        }
        plan->ops = ops;
        *cap = n;
    }
    plan->ops[plan->count++] = *op;
    return KD_OK;
}

kd_op_kind kd_op_kind_for(const kd_leftover *l)
{
    switch (l->kind) {
    case KD_LEFTOVER_REGISTRY:
        return KD_OP_DELETE_REGKEY;
    case KD_LEFTOVER_SERVICE:
        return KD_OP_DELETE_SERVICE;
    case KD_LEFTOVER_TASK:
        return KD_OP_DELETE_TASK;
    case KD_LEFTOVER_LAUNCHD:
        return KD_OP_DELETE_LAUNCHD;
    case KD_LEFTOVER_DOCK:
        return KD_OP_REMOVE_DOCK;
    case KD_LEFTOVER_RECEIPT:
        return KD_OP_FORGET_RECEIPT;
    default:
        return KD_OP_DELETE_PATH;
    }
}

/* Ordre au sein d'un logiciel : fermer l'app, lancer son désinstalleur,
 * arrêter ce qui tourne (services, tâches, launchd), puis supprimer. */
static int rank(kd_op_kind kind)
{
    switch (kind) {
    case KD_OP_QUIT_APP:
        return 0;
    case KD_OP_RUN_UNINSTALLER:
        return 1;
    case KD_OP_DELETE_SERVICE:
        return 2;
    case KD_OP_DELETE_TASK:
        return 3;
    case KD_OP_DELETE_LAUNCHD:
        return 4;
    case KD_OP_DELETE_REGKEY:
        return 5;
    case KD_OP_DELETE_PATH:
        return 6;
    case KD_OP_REMOVE_DOCK:
        return 7;
    default:
        return 8;
    }
}

static int compare_rank(const void *a, const void *b)
{
    const kd_op *oa = a, *ob = b;
    int d = rank(oa->kind) - rank(ob->kind);
    return d != 0 ? d : (oa < ob ? -1 : (oa > ob));
}

kd_status kd_plan_build(const kd_inventory *inv, const kd_plan_input *inputs, size_t count, kd_plan **out)
{
    if (inv == NULL || (inputs == NULL && count > 0) || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    kd_plan *plan = calloc(1, sizeof *plan);
    if (plan == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    size_t cap = 0;
    kd_status st = KD_OK;

    for (size_t n = 0; st == KD_OK && n < count; n++) {
        const kd_plan_input *in = &inputs[n];
        if (in->app >= inv->count) {
            st = kd_fail(KD_ERR_INVALID, "logiciel inconnu dans le lot");
            break;
        }
        const kd_app *app = &inv->apps[in->app];
        size_t first = plan->count;

        if (app->location != NULL) {
            kd_op op = {KD_OP_QUIT_APP, in->app, kd_strdup(app->id), kd_strdup(app->location), kd_strdup(app->bundle_id),
                        -1, 0, false, KD_TRUST_NONE, 0};
            st = op.target ? push(plan, &cap, &op) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        }

        if (st == KD_OK && app->uninstaller != NULL) {
            char *signer = NULL;
            kd_op op = {KD_OP_RUN_UNINSTALLER, in->app, kd_strdup(app->id), kd_strdup(app->uninstaller), NULL, -1, 0,
                        /* Jamais en administrateur un désinstalleur déclaré
                         * côté utilisateur (F5.4). */
                        app->id != NULL && strncmp(app->id, "HKCU", 4) != 0, KD_TRUST_NONE, 0};
            op.trust = kd_sys_uninstaller_trust(app, &signer);
            op.detail = signer;
            st = op.target ? push(plan, &cap, &op) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        }

        for (size_t i = 0; st == KD_OK && in->leftovers != NULL && i < in->leftovers->count; i++) {
            const kd_leftover *l = &in->leftovers->items[i];
            bool chosen = l->confidence == KD_CONFIDENCE_SAFE || (in->checked != NULL && in->checked[i]);
            if (!chosen) {
                continue;
            }
            kd_op op = {kd_op_kind_for(l), in->app, kd_strdup(app->id), kd_strdup(l->location), NULL, l->size, l->files,
                        l->needs_admin, KD_TRUST_NONE, 0};
            if (op.kind == KD_OP_DELETE_PATH && !op.needs_admin) {
                op.needs_admin = kd_sys_path_needs_admin(l->location);
            }
            if (op.kind == KD_OP_REMOVE_DOCK) {
                free(op.target);
                op.target = kd_strdup(app->location); /* l'icône est retrouvée par le chemin de l'app */
            }
            st = op.target ? push(plan, &cap, &op) : kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        }
        if (st == KD_OK) {
            qsort(plan->ops + first, plan->count - first, sizeof *plan->ops, compare_rank);
        }
    }

    if (st != KD_OK) {
        kd_plan_free(plan);
        return st;
    }
    *out = plan;
    return KD_OK;
}

/* ---------- Sérialisation (ADR-030) ---------- */

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    bool failed;
} text_buf;

static void append_raw(text_buf *t, const char *s, size_t n)
{
    if (t->failed) {
        return;
    }
    if (t->len + n + 1 > t->cap) {
        size_t cap = (t->cap + n + 1) * 2;
        char *b = realloc(t->buf, cap);
        if (b == NULL) {
            t->failed = true;
            return;
        }
        t->buf = b;
        t->cap = cap;
    }
    memcpy(t->buf + t->len, s, n);
    t->len += n;
    t->buf[t->len] = '\0';
}

/* Tabulation, saut de ligne et barre oblique inverse sont échappés. */
static void append_escaped(text_buf *t, const char *s)
{
    for (const char *p = s ? s : ""; *p; p++) {
        if (*p == '\t') {
            append_raw(t, "\\t", 2);
        } else if (*p == '\n') {
            append_raw(t, "\\n", 2);
        } else if (*p == '\\') {
            append_raw(t, "\\\\", 2);
        } else {
            append_raw(t, p, 1);
        }
    }
}

char *kd_plan_serialize(const kd_plan *plan)
{
    text_buf t = {0};
    append_raw(&t, "", 0);
    for (size_t i = 0; plan != NULL && i < plan->count; i++) {
        const kd_op *op = &plan->ops[i];
        char head[160];
        int n = snprintf(head, sizeof head, "%d\t%zu\t%d\t%d\t%" PRId64 "\t%" PRId64 "\t%d\t", (int)op->kind,
                         op->app, op->needs_admin ? 1 : 0, (int)op->trust, op->size, op->files, op->timeout_min);
        append_raw(&t, head, (size_t)n);
        append_escaped(&t, op->target);
        append_raw(&t, "\t", 1);
        append_escaped(&t, op->detail);
        append_raw(&t, "\t", 1);
        append_escaped(&t, op->app_id);
        append_raw(&t, "\n", 1);
    }
    if (t.failed) {
        free(t.buf);
        return NULL;
    }
    return t.buf;
}

static char *unescape(const char *s, size_t n)
{
    char *out = malloc(n + 1);
    if (out == NULL) {
        return NULL;
    }
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\\' && i + 1 < n) {
            char c = s[++i];
            out[o++] = c == 't' ? '\t' : c == 'n' ? '\n' : c;
        } else {
            out[o++] = s[i];
        }
    }
    out[o] = '\0';
    return out;
}

kd_status kd_plan_parse(const char *text, kd_plan **out)
{
    if (text == NULL || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    kd_plan *plan = calloc(1, sizeof *plan);
    if (plan == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    size_t cap = 0;
    kd_status st = KD_OK;
    const char *line = text;
    while (st == KD_OK && *line) {
        const char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) : strlen(line);
        /* 10 champs : 7 numériques, la cible, le détail et l'identifiant du logiciel. */
        const char *fields[10];
        size_t lens[10];
        size_t nf = 0;
        const char *f = line;
        for (size_t i = 0; i <= len && nf < 10; i++) {
            if (i == len || line[i] == '\t') {
                fields[nf] = f;
                lens[nf] = (size_t)(line + i - f);
                nf++;
                f = line + i + 1;
            }
        }
        if (len > 0) {
            if (nf != 10) {
                st = kd_fail(KD_ERR_INVALID, "plan illisible");
                break;
            }
            kd_op op = {0};
            long long v[7];
            for (int k = 0; k < 7; k++) {
                char num[32];
                size_t m = lens[k] < sizeof num - 1 ? lens[k] : sizeof num - 1;
                memcpy(num, fields[k], m);
                num[m] = '\0';
                v[k] = strtoll(num, NULL, 10);
            }
            if (v[0] < KD_OP_QUIT_APP || v[0] > KD_OP_FORGET_RECEIPT || v[3] < KD_TRUST_NONE ||
                v[3] > KD_TRUST_MISMATCH || v[1] < 0 || v[6] < 0 || v[6] > 24 * 60) {
                st = kd_fail(KD_ERR_INVALID, "opération inconnue dans le plan");
                break;
            }
            op.kind = (kd_op_kind)v[0];
            op.app = (size_t)v[1];
            op.needs_admin = v[2] != 0;
            op.trust = (kd_trust)v[3];
            op.size = v[4];
            op.files = v[5];
            op.timeout_min = (int)v[6];
            op.target = unescape(fields[7], lens[7]);
            op.detail = lens[8] ? unescape(fields[8], lens[8]) : NULL;
            op.app_id = unescape(fields[9], lens[9]);
            if (op.target == NULL || op.target[0] == '\0' || op.app_id == NULL || op.app_id[0] == '\0') {
                free(op.target);
                free(op.detail);
                free(op.app_id);
                st = kd_fail(KD_ERR_INVALID, "opération sans cible dans le plan");
                break;
            }
            st = push(plan, &cap, &op);
        }
        line = end ? end + 1 : line + len;
    }
    if (st != KD_OK) {
        kd_plan_free(plan);
        return st;
    }
    *out = plan;
    return KD_OK;
}
