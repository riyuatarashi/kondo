// SPDX-License-Identifier: GPL-3.0-only
// Côté processus administrateur (ADR-030) : chaque opération reçue est
// revérifiée contre l'analyse refaite ici, puis exécutée.
#include "internal.h"

#include <stdlib.h>

struct kd_helper {
    kd_inventory *inv;
    kd_validator *validator;
};

kd_status kd_helper_new(kd_helper **out)
{
    if (out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    kd_helper *h = calloc(1, sizeof *h);
    if (h == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    kd_harden_process();
    kd_status st = kd_inventory_load(&h->inv);
    if (st == KD_OK) {
        st = kd_validator_new(h->inv, &h->validator);
    }
    if (st != KD_OK) {
        kd_helper_free(h);
        return st;
    }
    *out = h;
    return KD_OK;
}

typedef struct {
    kd_report_fn report;
    void *user;
    int64_t freed;
} helper_report;

static void count_freed(const kd_op *op, const char *action, const char *location, int64_t freed, void *user)
{
    helper_report *r = user;
    r->freed += freed;
    if (r->report != NULL) {
        r->report(op, action, location, freed, r->user);
    }
}

kd_status kd_helper_execute(kd_helper *helper, const char *line, kd_report_fn report, void *user, int64_t *freed)
{
    if (helper == NULL || line == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    kd_plan *plan = NULL;
    kd_status st = kd_plan_parse(line, &plan);
    if (st != KD_OK) {
        return st;
    }
    if (plan->count != 1) {
        kd_plan_free(plan);
        return kd_fail(KD_ERR_INVALID, "une opération à la fois");
    }
    const kd_op *op = &plan->ops[0];
    size_t index = kd_validator_check(helper->validator, op, NULL);
    if (index == (size_t)-1) {
        kd_plan_free(plan);
        return KD_ERR_REFUSED; /* message déjà posé par le validateur */
    }
    helper_report r = {report, user, 0};
    st = kd_op_execute(op, &helper->inv->apps[index], count_freed, &r, NULL);
    if (freed != NULL) {
        *freed = r.freed;
    }
    kd_plan_free(plan);
    return st;
}

void kd_helper_free(kd_helper *helper)
{
    if (helper == NULL) {
        return;
    }
    kd_validator_free(helper->validator);
    kd_inventory_free(helper->inv);
    free(helper);
}
