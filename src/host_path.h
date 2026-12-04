/*
 * Host paths in the game's own code, spelled once for Windows and Linux
 * (native Linux, TCHAR style: user 2026-11-30).
 *
 * Windows: every name below is a macro for exactly the call the code made
 * before (WCHAR, L"...", swprintf_s, FindFirstFileW ...), so Windows compiles
 * the same code (checked with _work\nl\objsnap.ps1). Linux: host paths are
 * UTF-8 char strings and the calls are the toolkit's narrow ones
 * (win32_compat), which take '\\' as a separator like Win32 does, so a path
 * built as HOST_T("%s\\%s") works on both. A path from the system itself
 * (the program's own file name) has '/' on Linux: look for its last
 * separator with host_last_sep, not host_strrchr(p, HOST_T('\\')).
 *
 *   HOST_CHAR          WCHAR / char
 *   HOST_T("x")        L"x" / "x" (also characters: HOST_T('\\'))
 *   "%" HOST_PRIs      a host string in a narrow printf (%S / %s); in a
 *                      host_snprintf format a host string is plain %s on both
 *
 * Text that is UTF-16 on both (save names in SaveMeta.xbx, the guest's own
 * strings): WCHAR (16-bit on Linux too, the toolkit's xbox_winnt.h), U16_T
 * literals and the u16_ names at the end.
 */
#ifndef CONKER_HOST_PATH_H
#define CONKER_HOST_PATH_H

#ifdef _WIN32

#define HOST_CHAR              WCHAR
#define HOST_T(s)              L##s
#define HOST_PRIs              "S"
#define HOST_FIND_DATA         WIN32_FIND_DATAW

#define host_find_first        FindFirstFileW
#define host_find_next         FindNextFileW
#define host_attributes        GetFileAttributesW
#define host_attributes_ex     GetFileAttributesExW
#define host_create_dir        CreateDirectoryW
#define host_copy_file         CopyFileW
#define host_move_file         MoveFileExW
#define host_delete_file       DeleteFileW
#define host_create_file       CreateFileW
#define host_module_name       GetModuleFileNameW
#define host_final_path        GetFinalPathNameByHandleW
#define host_from_narrow       MultiByteToWideChar
#define host_to_narrow         WideCharToMultiByte

#define host_snprintf          swprintf_s
#define host_strcpy            wcscpy_s
#define host_strncpy           wcsncpy
#define host_strcat            wcscat_s
#define host_strcmp            wcscmp
#define host_strncmp           wcsncmp
#define host_stricmp           _wcsicmp
#define host_strnicmp          _wcsnicmp
#define host_strlen            wcslen
#define host_strchr            wcschr
#define host_strrchr           wcsrchr
#define host_isxdigit          iswxdigit
#define host_last_sep(p)       wcsrchr(p, L'\\')

/* The command line as host strings (caff_tool.c). */
#define host_argv(pargc)       CommandLineToArgvW(GetCommandLineW(), pargc)
#define host_argv_free         LocalFree

#define U16_T(s)               L##s
#define U16_PRIs               "S"
#define U16_LOG(s)             s
#define u16_strlen             wcslen
#define u16_strcpy             wcscpy_s
#define u16_strncpy            wcsncpy_s
#define u16_strncmp            wcsncmp
#define u16_strstr             wcsstr
#define u16_strcspn            wcscspn

#else /* Linux: UTF-8 host paths */

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define HOST_CHAR              char
#define HOST_T(s)              s
#define HOST_PRIs              "s"
#define HOST_FIND_DATA         WIN32_FIND_DATAA

#define host_find_first        FindFirstFileA
#define host_find_next         FindNextFileA
#define host_attributes        GetFileAttributesA
#define host_attributes_ex     GetFileAttributesExA
#define host_create_dir        CreateDirectoryA
#define host_copy_file         CopyFileA
#define host_move_file         MoveFileExA
#define host_delete_file       DeleteFileA
#define host_create_file       CreateFileA
#define host_module_name       GetModuleFileNameA
#define host_final_path        GetFinalPathNameByHandleA

/* MultiByteToWideChar / WideCharToMultiByte between UTF-8 (or the narrow
 * code page) and a host string: both UTF-8 here, so a copy (cp and flags
 * unused; slen -1 only, as every caller passes). As those: the characters
 * written with the 0, or 0 when it doesn't fit. */
static inline int host_narrow_copy(const char *s, int slen, char *d, int dlen)
{
    size_t n;

    if (!s || slen != -1 || !d || dlen <= 0)
        return 0;
    n = strlen(s) + 1;
    if (n > (size_t)dlen) {
        d[0] = 0;
        return 0;
    }
    memcpy(d, s, n);
    return (int)n;
}
#define host_from_narrow(cp, flags, s, slen, d, dlen) \
    host_narrow_copy((s), (slen), (d), (dlen))
#define host_to_narrow(cp, flags, s, slen, d, dlen, defchar, used) \
    host_narrow_copy((s), (slen), (d), (dlen))

#define host_snprintf          snprintf
#define host_strcpy            strcpy_s
#define host_strncpy           strncpy
#define host_strcat            strcat_s
#define host_strcmp            strcmp
#define host_strncmp           strncmp
#define host_stricmp           strcasecmp
#define host_strnicmp          strncasecmp
#define host_strlen            strlen
#define host_strchr            strchr
#define host_strrchr           strrchr
#define host_isxdigit(c)       isxdigit((unsigned char)(c))

static inline char *host_last_sep(char *p)
{
    char *a = strrchr(p, '/'), *b = strrchr(p, '\\');
    return !a ? b : !b ? a : a > b ? a : b;
}

#define host_argv(pargc)       (*(pargc) = __argc, __argv)
#define host_argv_free(v)      ((void)(v))

/* UTF-16 text: WCHAR is uint16_t here, wchar_t 32-bit, so the wcs calls
 * don't fit it. */
#define U16_T(s)               u##s

static inline size_t u16_strlen(const WCHAR *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

static inline int u16_strncpy(WCHAR *d, size_t n, const WCHAR *s, size_t count)
{
    size_t i;

    if (!d || !n)
        return 22;                              /* EINVAL */
    for (i = 0; i < count && s[i]; i++) {
        if (i + 1 >= n) {
            d[0] = 0;
            return 34;                          /* ERANGE */
        }
        d[i] = s[i];
    }
    d[i] = 0;
    return 0;
}

static inline int u16_strcpy(WCHAR *d, size_t n, const WCHAR *s)
{
    return u16_strncpy(d, n, s, (size_t)-1);
}

static inline int u16_strncmp(const WCHAR *a, const WCHAR *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b)
            return *a < *b ? -1 : 1;
        if (!*a)
            return 0;
    }
    return 0;
}

static inline WCHAR *u16_strstr(const WCHAR *h, const WCHAR *needle)
{
    size_t k = u16_strlen(needle);

    for (; *h; h++)
        if (!u16_strncmp(h, needle, k))
            return (WCHAR *)h;
    return k ? NULL : (WCHAR *)h;
}

static inline size_t u16_strcspn(const WCHAR *s, const WCHAR *reject)
{
    size_t n = 0;

    for (; s[n]; n++)
        for (const WCHAR *r = reject; *r; r++)
            if (s[n] == *r)
                return n;
    return n;
}

/* UTF-16 to UTF-8 (a lone surrogate becomes U+FFFD); cut short to fit. */
static inline void u16_to_utf8(const WCHAR *s, char *out, size_t cap)
{
    size_t o = 0;

    if (!cap)
        return;
    while (*s) {
        unsigned c = *s++;
        char b[4];
        size_t k;

        if (c >= 0xD800 && c < 0xDC00 && *s >= 0xDC00 && *s < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (*s++ - 0xDC00);
        else if (c >= 0xD800 && c < 0xE000)
            c = 0xFFFD;
        if (c < 0x80) {
            b[0] = (char)c;
            k = 1;
        } else if (c < 0x800) {
            b[0] = (char)(0xC0 | c >> 6);
            b[1] = (char)(0x80 | (c & 0x3F));
            k = 2;
        } else if (c < 0x10000) {
            b[0] = (char)(0xE0 | c >> 12);
            b[1] = (char)(0x80 | (c >> 6 & 0x3F));
            b[2] = (char)(0x80 | (c & 0x3F));
            k = 3;
        } else {
            b[0] = (char)(0xF0 | c >> 18);
            b[1] = (char)(0x80 | (c >> 12 & 0x3F));
            b[2] = (char)(0x80 | (c >> 6 & 0x3F));
            b[3] = (char)(0x80 | (c & 0x3F));
            k = 4;
        }
        if (o + k >= cap)
            break;
        memcpy(out + o, b, k);
        o += k;
    }
    out[o] = 0;
}

/* A UTF-16 string for a log line's "%" U16_PRIs (a few at a time). */
static inline const char *u16_log(const WCHAR *s)
{
    static __thread char buf[4][256];
    static __thread unsigned k;
    char *b = buf[k++ % 4];

    u16_to_utf8(s, b, sizeof buf[0]);
    return b;
}
#define U16_PRIs               "s"
#define U16_LOG(s)             u16_log(s)

#endif /* _WIN32 */

#endif /* CONKER_HOST_PATH_H */
