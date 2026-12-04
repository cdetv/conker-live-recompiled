/*
 * compat_msvc.c -- the parts of compat_msvc.h that are not one-liners
 * (native Linux build only; not compiled on Windows).
 *
 * scanf_s: MSVC's takes an unsigned size after every %s, %c and %[ pointer,
 * which plain scanf would read as the next pointer. The format is run one
 * conversion at a time (each segment through sscanf / fscanf with %n), so
 * the size can be dropped from the argument list -- and used as the field
 * width when the format gives none, which is what it protects.
 * A %n counts from the start of the text, not of its segment (sscanf_s: the
 * segments' consumed counts are added; session 15, boss_rush.c's leaderboard
 * names were cut there), and is no conversion that can fail.
 */
#if !defined(_WIN32)

#include "compat_msvc.h"
#include <stdarg.h>

typedef struct { const char *s; size_t pos; FILE *f; } scan_src;

/* One segment: literal text / whitespace, then at most one conversion. */
static int scan_seg(scan_src *src, const char *seg, void *ptr, int *done)
{
    char f2[192];
    int n = -1, r;
    snprintf(f2, sizeof f2, "%s%%n", seg);
    if (src->f) {
        r = ptr ? fscanf(src->f, f2, ptr, &n) : fscanf(src->f, f2, &n);
    } else {
        r = ptr ? sscanf(src->s + src->pos, f2, ptr, &n) : sscanf(src->s + src->pos, f2, &n);
        if (n >= 0) src->pos += (size_t)n;
    }
    *done = (n >= 0);
    return r;
}

static int scan_engine(scan_src *src, const char *fmt, va_list ap)
{
    int assigned = 0;
    const char *p = fmt;
    while (*p) {
        char seg[160];
        size_t sl = 0;
        int has_conv = 0, suppress = 0, width = -1, str_like = 0;
        char conv = 0, len_mod = 0;     /* the conversion's letter, its length modifier (one) */
        void *ptr = NULL;
        /* literal text up to a conversion (%% stays literal) */
        while (*p && sl < 64) {
            if (p[0] == '%' && p[1] == '%') { seg[sl++] = '%'; seg[sl++] = '%'; p += 2; continue; }
            if (p[0] == '%') break;
            seg[sl++] = *p++;
        }
        if (*p == '%') {
            const char *len_at, *conv_at;
            size_t len_n, conv_n;
            p++;
            if (*p == '*') { suppress = 1; p++; }
            if (*p >= '0' && *p <= '9') width = (int)strtol(p, (char **)&p, 10);
            len_at = p;
            while (*p == 'h' || *p == 'l' || *p == 'L' || *p == 'z' || *p == 'j' || *p == 't') p++;
            len_n = (size_t)(p - len_at);
            conv_at = p;
            if (*p == '[') {
                p++;
                if (*p == '^') p++;
                if (*p == ']') p++;
                while (*p && *p != ']') p++;
                if (*p) p++;
                str_like = 1;
            } else {
                str_like = (*p == 's' || *p == 'c');
                if (*p) p++;
            }
            conv_n = (size_t)(p - conv_at);
            conv = *conv_at;
            len_mod = len_n == 1 ? *len_at : len_n ? '?' : 0;
            has_conv = 1;
            if (!suppress) ptr = va_arg(ap, void *);
            if (str_like && !suppress) {
                unsigned size = va_arg(ap, unsigned);
                /* %s / %[ without a width: the buffer's size bounds it (%c keeps 1) */
                if (width < 0 && size > 1 && *conv_at != 'c') width = (int)size - 1;
            }
            /* rebuild the spec: % [*] [width] [length] conversion */
            if (sl + 24 + len_n + conv_n >= sizeof seg) return assigned;
            seg[sl++] = '%';
            if (suppress) seg[sl++] = '*';
            if (width >= 0) sl += (size_t)snprintf(seg + sl, sizeof seg - sl, "%d", width);
            memcpy(seg + sl, len_at, len_n); sl += len_n;
            memcpy(seg + sl, conv_at, conv_n); sl += conv_n;
        }
        seg[sl] = 0;
        if (!has_conv) {
            int done;
            scan_seg(src, seg, NULL, &done);
            break;
        }
        if (conv == 'n') {
            /* %n: what the whole text has consumed so far (sscanf_s), MSVC's count. The
             * segment's own %n counts from the segment's start; the text's place is added. */
            const size_t before = src->pos;
            int done;
            scan_seg(src, seg, suppress ? NULL : ptr, &done);
            if (!done)
                return assigned;
            if (!suppress && !src->f) {
                const size_t at = src->pos - before;    /* what this segment consumed */
                const size_t total = before + at;
                if (len_mod == 0)
                    *(int *)ptr = (int)total;
                else if (len_mod == 'l')
                    *(long *)ptr = (long)total;
                else if (len_mod == 'h')
                    *(short *)ptr = (short)total;
                else if (len_mod == 'z')
                    *(size_t *)ptr = total;
            }
            continue;
        }
        {
            int done, r = scan_seg(src, seg, suppress ? NULL : ptr, &done);
            if (r == EOF) return assigned ? assigned : EOF;
            if (!suppress) {
                if (r < 1) return assigned;
                assigned++;
            } else if (!done) {
                return assigned;
            }
        }
    }
    return assigned;
}

int compat_sscanf_s(const char *str, const char *fmt, ...)
{
    scan_src src = { str, 0, NULL };
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = scan_engine(&src, fmt, ap);
    va_end(ap);
    return r;
}

int compat_fscanf_s(FILE *f, const char *fmt, ...)
{
    scan_src src = { NULL, 0, f };
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = scan_engine(&src, fmt, ap);
    va_end(ap);
    return r;
}

size_t compat_wcs_to_utf8(const wchar_t *w, char *out, size_t out_size)
{
    size_t o = 0;
    if (!out || !out_size) return 0;
    for (; w && *w; w++) {
        uint32_t c = (uint32_t)*w;
        char b[4];
        size_t n;
        if (c < 0x80) { b[0] = (char)c; n = 1; }
        else if (c < 0x800) { b[0] = (char)(0xC0 | (c >> 6)); b[1] = (char)(0x80 | (c & 0x3F)); n = 2; }
        else if (c < 0x10000) { b[0] = (char)(0xE0 | (c >> 12)); b[1] = (char)(0x80 | ((c >> 6) & 0x3F));
                                b[2] = (char)(0x80 | (c & 0x3F)); n = 3; }
        else { b[0] = (char)(0xF0 | (c >> 18)); b[1] = (char)(0x80 | ((c >> 12) & 0x3F));
               b[2] = (char)(0x80 | ((c >> 6) & 0x3F)); b[3] = (char)(0x80 | (c & 0x3F)); n = 4; }
        if (o + n >= out_size) break;
        memcpy(out + o, b, n);
        o += n;
    }
    out[o] = 0;
    return o;
}

int __argc;
char **__argv;

int MessageBoxW(void *hwnd, const wchar_t *text, const wchar_t *title, unsigned type)
{
    char t[512], m[2048];
    (void)hwnd;
    compat_wcs_to_utf8(title, t, sizeof t);
    compat_wcs_to_utf8(text, m, sizeof m);
    fprintf(stderr, "[MSGBOX] %s: %s\n", t, m);
    fflush(stderr);
    return (type & 0xF) == 0x4 ? 7 /* IDNO */ : 1 /* IDOK */;
}

errno_t _wfopen_s(FILE **f, const wchar_t *path, const wchar_t *mode)
{
    char p8[4096], m8[16];
    if (!f) return EINVAL;
    compat_wcs_to_utf8(path, p8, sizeof p8);
    compat_wcs_to_utf8(mode, m8, sizeof m8);
    *f = fopen(p8, m8);
    return *f ? 0 : errno;
}

#endif /* !_WIN32 */
