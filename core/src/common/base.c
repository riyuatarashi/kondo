// SPDX-License-Identifier: GPL-3.0-only
// Erreurs, chaînes et liste extensible.
#include "internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Thread_local char last_error[512] = "";

const char *kd_last_error(void)
{
    return last_error;
}

kd_status kd_fail(kd_status status, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_error, sizeof last_error, fmt, ap);
    va_end(ap);
    return status;
}

char *kd_strdup(const char *s)
{
    if (s == NULL) {
        return NULL;
    }
    size_t n = strlen(s) + 1;
    char *copy = malloc(n);
    if (copy != NULL) {
        memcpy(copy, s, n);
    }
    return copy;
}

void kd_app_clear(kd_app *app)
{
    free(app->id);
    free(app->name);
    free(app->publisher);
    free(app->version);
    free(app->location);
    free(app->icon);
    free(app->bundle_id);
    free(app->uninstaller);
    free(app->msi_product);
    memset(app, 0, sizeof *app);
}

kd_status kd_app_list_push(kd_app_list *list, const kd_app *app)
{
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 64;
        kd_app *items = realloc(list->items, cap * sizeof *items);
        if (items == NULL) {
            return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
        }
        list->items = items;
        list->cap = cap;
    }
    list->items[list->count++] = *app;
    return KD_OK;
}

void kd_image_free(kd_image *img)
{
    if (img != NULL) {
        free(img->rgba);
        img->rgba = NULL;
        img->width = img->height = 0;
    }
}

kd_status kd_app_icon(const kd_app *app, int size, kd_image *out)
{
    if (app == NULL || out == NULL || size <= 0) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    return kd_sys_icon(app, size, out);
}

kd_status kd_data_dir(char **out)
{
    if (out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    return kd_sys_data_dir(out);
}
