/* Native Linux build: SHA-1 and HMAC-SHA1 for the two BCrypt users
 * (main.c's default.xbe check, edit_save.c's save signature), on the
 * toolkit's own software SHA-1 (kernel/kernel_crypto.c: 92-byte context,
 * FIPS 180-1; declared in kernel.h). No new dependency. POSIX only;
 * Windows keeps BCrypt. */
#ifndef CONKER_SHA1_POSIX_H
#define CONKER_SHA1_POSIX_H
#if !defined(_WIN32)
#include <stdint.h>
#include <string.h>
#include "kernel.h"

static inline void compat_sha1(const void *data, size_t n, uint8_t out[20])
{
    XBOX_SHA_CONTEXT c;
    xbox_XcSHAInit(&c);
    xbox_XcSHAUpdate(&c, (const UCHAR *)data, (ULONG)n);
    xbox_XcSHAFinal(&c, out);
}

/* RFC 2104 with a key of at most 64 bytes (the save key is 16). */
static inline void compat_hmac_sha1(const uint8_t *key, size_t klen, const void *data, size_t n, uint8_t out[20])
{
    uint8_t pad[64], inner[20];
    XBOX_SHA_CONTEXT c;
    size_t i;
    memset(pad, 0, sizeof pad);
    memcpy(pad, key, klen > 64 ? 64 : klen);
    for (i = 0; i < 64; i++) pad[i] ^= 0x36;
    xbox_XcSHAInit(&c);
    xbox_XcSHAUpdate(&c, pad, 64);
    xbox_XcSHAUpdate(&c, (const UCHAR *)data, (ULONG)n);
    xbox_XcSHAFinal(&c, inner);
    for (i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5C;
    xbox_XcSHAInit(&c);
    xbox_XcSHAUpdate(&c, pad, 64);
    xbox_XcSHAUpdate(&c, inner, 20);
    xbox_XcSHAFinal(&c, out);
}
#endif
#endif
