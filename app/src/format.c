// SPDX-License-Identifier: GPL-3.0-only
#include "format.h"

#include <glib/gi18n.h>

gint64 kondo_size_base(void)
{
#ifdef _WIN32
    return 1024;
#else
    return 1000;
#endif
}

/* Nombre avec une décimale et une virgule, sans dépendre de la locale. */
static char *one_decimal(double value)
{
    char *s = g_strdup_printf("%.1f", value);
    for (char *p = s; *p; p++) {
        if (*p == '.') {
            *p = ',';
        }
    }
    return s;
}

char *kondo_format_size(gint64 bytes)
{
    double base = (double)kondo_size_base();
    double go = (double)bytes / (base * base * base);
    if (go >= 0.1) {
        g_autofree char *n = one_decimal(go);
        /* TRANSLATORS: taille en gigaoctets, par exemple « 40,2 Go » */
        return g_strdup_printf(_("%s Go"), n);
    }
    double mo = (double)bytes / (base * base);
    if (mo >= 1.0) {
        return g_strdup_printf(_("%.0f Mo"), mo);
    }
    return g_strdup_printf(_("%.0f Ko"), (double)bytes / base);
}

char *kondo_format_relative(gint64 when, gint64 now)
{
    g_autoptr(GDateTime) then_dt = g_date_time_new_from_unix_local(when);
    g_autoptr(GDateTime) now_dt = g_date_time_new_from_unix_local(now);
    if (then_dt == NULL || now_dt == NULL) {
        return g_strdup("—");
    }
    /* Écart en jours calendaires, pour que « hier » soit vraiment hier. */
    GDate a, b;
    g_date_set_dmy(&a, (GDateDay)g_date_time_get_day_of_month(then_dt), g_date_time_get_month(then_dt),
                   (GDateYear)g_date_time_get_year(then_dt));
    g_date_set_dmy(&b, (GDateDay)g_date_time_get_day_of_month(now_dt), g_date_time_get_month(now_dt),
                   (GDateYear)g_date_time_get_year(now_dt));
    int days = g_date_days_between(&a, &b);
    if (days <= 0) {
        return g_strdup(_("aujourd’hui"));
    }
    if (days == 1) {
        return g_strdup(_("hier"));
    }
    if (days < 7) {
        return g_strdup_printf(_("il y a %d jours"), days);
    }
    if (days < 30) {
        int weeks = days / 7;
        return g_strdup_printf(ngettext("il y a %d semaine", "il y a %d semaines", (unsigned long)weeks), weeks);
    }
    if (days < 365) {
        return g_strdup_printf(_("il y a %d mois"), days / 30);
    }
    int years = days / 365;
    return g_strdup_printf(ngettext("il y a %d an", "il y a %d ans", (unsigned long)years), years);
}

char *kondo_format_date(gint64 when)
{
    static const char *const months[] = {
        N_("janv."), N_("févr."), N_("mars"), N_("avr."), N_("mai"), N_("juin"),
        N_("juil."), N_("août"), N_("sept."), N_("oct."), N_("nov."), N_("déc."),
    };
    g_autoptr(GDateTime) dt = g_date_time_new_from_unix_local(when);
    if (dt == NULL) {
        return g_strdup("—");
    }
    return g_strdup_printf("%d %s %d", g_date_time_get_day_of_month(dt),
                           _(months[g_date_time_get_month(dt) - 1]), g_date_time_get_year(dt));
}
