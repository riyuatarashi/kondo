// SPDX-License-Identifier: GPL-3.0-only
// Inventaire commun aux deux OS : dédoublonnage, empreinte, mesure des tailles.
#include "internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Clé de dédoublonnage : nom, version et éditeur, sans casse ni accents. */
static void dedup_key(const kd_app *app, char *out, size_t cap)
{
    char name[256], version[64], publisher[128];
    kd_fold(app->name, name, sizeof name);
    kd_fold(app->version ? app->version : "", version, sizeof version);
    kd_fold(app->publisher ? app->publisher : "", publisher, sizeof publisher);
    snprintf(out, cap, "%s|%s|%s", name, version, publisher);
}

static int compare_names(const void *a, const void *b)
{
    return kd_app_compare(a, b, KD_SORT_NAME, 0, 0);
}

kd_status kd_inventory_load(kd_inventory **out)
{
    if (out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;

    kd_app_list list = {0};
    kd_status st = kd_sys_inventory(&list);
    if (st != KD_OK) {
        for (size_t i = 0; i < list.count; i++) {
            kd_app_clear(&list.items[i]);
        }
        free(list.items);
        return st;
    }

    /* Tri par nom, puis suppression des doublons (F1.1). Deux doublons ont le
     * même nom replié : après le tri, il suffit de comparer chaque entrée aux
     * entrées gardées qui portent ce même nom. */
    qsort(list.items, list.count, sizeof *list.items, compare_names);
    size_t kept = 0;
    for (size_t i = 0; i < list.count; i++) {
        char key[512], name[256];
        dedup_key(&list.items[i], key, sizeof key);
        kd_fold(list.items[i].name, name, sizeof name);
        bool duplicate = false;
        for (size_t j = kept; j > 0; j--) {
            char other_name[256], other_key[512];
            kd_fold(list.items[j - 1].name, other_name, sizeof other_name);
            if (strcmp(other_name, name) != 0) {
                break;
            }
            dedup_key(&list.items[j - 1], other_key, sizeof other_key);
            if (strcmp(other_key, key) == 0) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            kd_app_clear(&list.items[i]);
            continue;
        }
        list.items[kept++] = list.items[i];
    }

    kd_inventory *inv = malloc(sizeof *inv);
    if (inv == NULL) {
        for (size_t i = 0; i < kept; i++) {
            kd_app_clear(&list.items[i]);
        }
        free(list.items);
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    inv->apps = list.items;
    inv->count = kept;
    *out = inv;
    return KD_OK;
}

void kd_inventory_free(kd_inventory *inv)
{
    if (inv == NULL) {
        return;
    }
    for (size_t i = 0; i < inv->count; i++) {
        kd_app_clear(&inv->apps[i]);
    }
    free(inv->apps);
    free(inv);
}

kd_status kd_size_measure(const char *path, int64_t *out_bytes, const volatile int *cancel)
{
    if (path == NULL || out_bytes == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out_bytes = 0;
    return kd_sys_size(path, out_bytes, NULL, cancel);
}

/* FNV-1a 64 bits : suffisant pour détecter un changement, pas pour la sécurité. */
static uint64_t fnv1a(uint64_t h, const char *s)
{
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        h ^= *p;
        h *= 1099511628211ULL;
    }
    h ^= 0x1f; /* séparateur entre les champs */
    h *= 1099511628211ULL;
    return h;
}

kd_status kd_app_fingerprint(const kd_app *app, char out[17])
{
    if (app == NULL || out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    int64_t mtime = 0;
    if (app->location != NULL && kd_sys_mtime(app->location, &mtime) != KD_OK) {
        mtime = 0;
    }
    char numbers[64];
    snprintf(numbers, sizeof numbers, "%" PRId64 "|%" PRId64, mtime, app->declared_size);

    uint64_t h = 14695981039346656037ULL;
    h = fnv1a(h, app->id);
    h = fnv1a(h, app->version);
    h = fnv1a(h, app->location);
    h = fnv1a(h, numbers);
    snprintf(out, 17, "%016" PRIx64, h);
    return KD_OK;
}
