// SPDX-License-Identifier: GPL-3.0-only
// Recherche par sous-chaîne sans casse ni accents (F2.1), et tri (F2.2).
#include "internal.h"

#include <string.h>

/* Lettre de base des caractères latins U+00C0 à U+00FF (« = » : inchangé). */
static const char *const latin1[64] = {
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", "=", "o", "u", "u", "u", "u", "y", "th", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", "=", "o", "u", "u", "u", "u", "y", "th", "y",
};

/* Plages de U+0100 à U+017F (Latin étendu A) et leur lettre de base. */
static const struct {
    unsigned first, last;
    const char *base;
} latin_ext[] = {
    {0x100, 0x105, "a"}, {0x106, 0x10D, "c"}, {0x10E, 0x111, "d"}, {0x112, 0x11B, "e"},
    {0x11C, 0x123, "g"}, {0x124, 0x127, "h"}, {0x128, 0x131, "i"}, {0x132, 0x133, "ij"},
    {0x134, 0x135, "j"}, {0x136, 0x138, "k"}, {0x139, 0x142, "l"}, {0x143, 0x14B, "n"},
    {0x14C, 0x151, "o"}, {0x152, 0x153, "oe"}, {0x154, 0x159, "r"}, {0x15A, 0x161, "s"},
    {0x162, 0x167, "t"}, {0x168, 0x173, "u"}, {0x174, 0x175, "w"}, {0x176, 0x178, "y"},
    {0x179, 0x17E, "z"}, {0x17F, 0x17F, "s"},
};

/* Décode un caractère UTF-8 ; renvoie sa longueur en octets (1 si invalide). */
static size_t utf8_decode(const unsigned char *s, unsigned *cp)
{
    if (s[0] < 0x80) {
        *cp = s[0];
        return 1;
    }
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        *cp = ((unsigned)(s[0] & 0x1F) << 6) | (s[1] & 0x3F);
        return 2;
    }
    if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *cp = ((unsigned)(s[0] & 0x0F) << 12) | ((unsigned)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        return 3;
    }
    if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 &&
        (s[3] & 0xC0) == 0x80) {
        *cp = ((unsigned)(s[0] & 0x07) << 18) | ((unsigned)(s[1] & 0x3F) << 12) |
              ((unsigned)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        return 4;
    }
    *cp = s[0];
    return 1;
}

static const char *fold_cp(unsigned cp)
{
    if (cp >= 0xC0 && cp <= 0xFF) {
        const char *base = latin1[cp - 0xC0];
        return base[0] == '=' ? NULL : base;
    }
    for (size_t i = 0; i < sizeof latin_ext / sizeof latin_ext[0]; i++) {
        if (cp >= latin_ext[i].first && cp <= latin_ext[i].last) {
            return latin_ext[i].base;
        }
    }
    return NULL;
}

void kd_fold(const char *in, char *out, size_t cap)
{
    if (cap == 0) {
        return;
    }
    size_t o = 0;
    const unsigned char *p = (const unsigned char *)(in ? in : "");
    while (*p) {
        unsigned cp;
        size_t len = utf8_decode(p, &cp);
        char ascii[2] = {0, 0};
        const char *repl = NULL;
        if (cp < 0x80) {
            ascii[0] = (char)((cp >= 'A' && cp <= 'Z') ? cp + 32 : cp);
            repl = ascii;
        } else {
            repl = fold_cp(cp);
        }
        const char *src = repl ? repl : (const char *)p;
        size_t n = repl ? strlen(repl) : len;
        if (o + n >= cap) {
            break;
        }
        memcpy(out + o, src, n);
        o += n;
        p += len;
    }
    out[o] = '\0';
}

bool kd_app_matches(const kd_app *app, const char *query)
{
    char q[256];
    kd_fold(query, q, sizeof q);
    if (q[0] == '\0') {
        return true;
    }
    char field[512];
    kd_fold(app->name, field, sizeof field);
    if (strstr(field, q) != NULL) {
        return true;
    }
    if (app->publisher != NULL) {
        kd_fold(app->publisher, field, sizeof field);
        if (strstr(field, q) != NULL) {
            return true;
        }
    }
    return false;
}

static int compare_text(const char *a, const char *b)
{
    char fa[256], fb[256];
    kd_fold(a, fa, sizeof fa);
    kd_fold(b, fb, sizeof fb);
    int c = strcmp(fa, fb);
    return c != 0 ? c : strcmp(a ? a : "", b ? b : "");
}

static int compare_i64(int64_t a, int64_t b)
{
    return (a > b) - (a < b);
}

int kd_app_compare(const kd_app *a, const kd_app *b, kd_sort_key key, int64_t size_a, int64_t size_b)
{
    int c = 0;
    switch (key) {
    case KD_SORT_NAME:
        break;
    case KD_SORT_SIZE:
        c = compare_i64(size_a, size_b);
        break;
    case KD_SORT_PUBLISHER:
        /* Éditeur inconnu : rangé après les éditeurs connus. */
        if ((a->publisher == NULL) != (b->publisher == NULL)) {
            return a->publisher == NULL ? 1 : -1;
        }
        c = compare_text(a->publisher, b->publisher);
        break;
    case KD_SORT_INSTALL_DATE:
        c = compare_i64(a->install_date, b->install_date);
        break;
    case KD_SORT_LAST_USED:
        c = compare_i64(a->last_used, b->last_used);
        break;
    }
    return c != 0 ? c : compare_text(a->name, b->name);
}
