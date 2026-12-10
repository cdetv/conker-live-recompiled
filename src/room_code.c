/* Room codes: see room_code.h for the format. C11, no dependencies. */
#include "room_code.h"

#include <string.h>

#define VERSION 2u
#define KEY_BITS 13
#define LIMBS 6 /* 96 bits, 16 per limb, little endian */

typedef struct { uint32_t l[LIMBS]; } big;

static uint32_t mix32(uint32_t z)
{
    z += 0x9E3779B9u;
    z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
    z = (z ^ (z >> 13)) * 0xC2B2AE35u;
    return z ^ (z >> 16);
}

static uint32_t key_mask(uint32_t key) { return mix32(key ^ 0xA5C3E1F7u); }

/* masked: ip XOR mask; pf: 0, or 0x10000 | port. */
static uint32_t check_of(uint32_t masked, uint32_t pf, uint32_t key)
{
    uint32_t h = mix32(masked ^ 0x9E3779B9u);
    h = mix32(h ^ pf);
    h = mix32(h ^ ((key << 4) | VERSION));
    return (h >> 9) & 0x7Fu;
}

static void big_shl1(big *b)
{
    uint32_t carry = 0;
    for (int i = 0; i < LIMBS; i++) {
        uint32_t v = (b->l[i] << 1) | carry;
        carry = (v >> 16) & 1u;
        b->l[i] = v & 0xFFFFu;
    }
}

static void big_push(big *b, uint32_t v, int nbits)
{
    for (int i = nbits - 1; i >= 0; i--) {
        big_shl1(b);
        b->l[0] |= (v >> i) & 1u;
    }
}

static uint32_t big_pop(big *b, int nbits)
{
    uint32_t v = 0;
    for (int i = 0; i < nbits; i++) {
        v |= (b->l[0] & 1u) << i;
        for (int j = 0; j < LIMBS; j++)
            b->l[j] = (b->l[j] >> 1) | (j + 1 < LIMBS ? (b->l[j + 1] & 1u) << 15 : 0);
    }
    return v;
}

static int big_is_zero(const big *b)
{
    for (int i = 0; i < LIMBS; i++)
        if (b->l[i]) return 0;
    return 1;
}

/* b = b / 10, returns the remainder. */
static uint32_t big_divmod10(big *b)
{
    uint32_t rem = 0;
    for (int i = LIMBS - 1; i >= 0; i--) {
        uint32_t cur = (rem << 16) | b->l[i];
        b->l[i] = cur / 10u;
        rem = cur % 10u;
    }
    return rem;
}

/* b = b * 10 + d (21 digits < 2^70 always fit). */
static void big_muladd10(big *b, uint32_t d)
{
    uint32_t carry = d;
    for (int i = 0; i < LIMBS; i++) {
        uint32_t cur = b->l[i] * 10u + carry;
        b->l[i] = cur & 0xFFFFu;
        carry = cur >> 16;
    }
}

static uint32_t ip_host(uint32_t ip_be)
{
    unsigned char a[4];
    memcpy(a, &ip_be, 4);
    return ((uint32_t)a[0] << 24) | ((uint32_t)a[1] << 16) | ((uint32_t)a[2] << 8) | a[3];
}

static uint32_t ip_be_of(uint32_t ip)
{
    unsigned char a[4] = { (unsigned char)(ip >> 24), (unsigned char)(ip >> 16),
                           (unsigned char)(ip >> 8), (unsigned char)ip };
    uint32_t r;
    memcpy(&r, a, 4);
    return r;
}

int room_code_make(uint32_t ip_be, uint16_t port, uint32_t key, char *out, size_t n)
{
    if (!out || n == 0) return -1;
    out[0] = 0;
    if (key == 0 || key > ROOM_KEY_MAX) return -1;

    int has_port = port != 0 && port != ROOM_CODE_DEFAULT_PORT;
    uint32_t masked = ip_host(ip_be) ^ key_mask(key);
    uint32_t pf = has_port ? (0x10000u | port) : 0;

    big v;
    memset(&v, 0, sizeof v);
    big_push(&v, masked, 32);
    big_push(&v, has_port ? 1u : 0u, 1);
    if (has_port) big_push(&v, port, 16);
    big_push(&v, key, KEY_BITS);
    big_push(&v, check_of(masked, pf, key), 7);

    int count = has_port ? 21 : 16;
    char digits[21];
    for (int i = count - 1; i >= 0; i--) digits[i] = (char)('0' + big_divmod10(&v));

    size_t need = (size_t)count + (has_port ? 4 : 3) + 1;     /* the dashes and the end */
    if (need > n) return -1;
    size_t pos = 0;
    for (int i = 0; i < count; i++) {
        if (i && i % 4 == 0 && i <= 16) out[pos++] = '-';   /* 4-4-4-4[-5] */
        out[pos++] = digits[i];
    }
    out[pos] = 0;
    return 0;
}

int room_code_read(const char *code, uint32_t *ip_be, uint16_t *port, uint32_t *key,
                   const char **why)
{
    const char *dummy;
    if (!why) why = &dummy;
    *why = "";
    if (!code) { *why = "no code"; return -1; }

    big v;
    memset(&v, 0, sizeof v);
    int count = 0;
    for (const char *p = code; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= '0' && c <= '9') {
            if (count == 21) { *why = "wrong number of digits"; return -1; }
            big_muladd10(&v, (uint32_t)(c - '0'));
            count++;
        } else if (c == ' ' || c == '-' || c == '\t' || c == '\r' || c == '\n') {
            continue;
        } else {
            *why = "not a room code";
            return -1;
        }
    }
    if (count != 16 && count != 21) { *why = "wrong number of digits"; return -1; }

    uint32_t chk = big_pop(&v, 7);
    uint32_t k = big_pop(&v, KEY_BITS);
    uint32_t prt = 0;
    int has_port = count == 21;
    if (has_port) prt = big_pop(&v, 16);
    uint32_t flag = big_pop(&v, 1);
    uint32_t masked = big_pop(&v, 32);
    if (!big_is_zero(&v)) { *why = "not a room code"; return -1; }
    if (flag != (has_port ? 1u : 0u)) { *why = "check failed (a digit is wrong?)"; return -1; }
    uint32_t pf = has_port ? (0x10000u | prt) : 0;
    if (chk != check_of(masked, pf, k)) { *why = "check failed (a digit is wrong?)"; return -1; }
    if (k == 0) { *why = "not a room code"; return -1; }
    if (has_port && (prt == 0 || prt == ROOM_CODE_DEFAULT_PORT)) { *why = "not a room code"; return -1; }

    if (ip_be) *ip_be = ip_be_of(masked ^ key_mask(k));
    if (port) *port = has_port ? (uint16_t)prt : ROOM_CODE_DEFAULT_PORT;
    if (key) *key = k;
    return 0;
}

/* a.b.c.d[:port] with nothing else around it but spaces. */
static int read_address(const char *p, uint32_t *ip, uint32_t *prt)
{
    uint32_t parts[4], val;
    int digits;
    while (*p == ' ' || *p == '\t') p++;
    for (int i = 0; i < 4; i++) {
        val = 0;
        digits = 0;
        while (*p >= '0' && *p <= '9') {
            val = val * 10u + (uint32_t)(*p - '0');
            if (++digits > 3 || val > 255) return -1;
            p++;
        }
        if (!digits) return -1;
        parts[i] = val;
        if (i < 3) {
            if (*p != '.') return -1;
            p++;
        }
    }
    *prt = ROOM_CODE_DEFAULT_PORT;
    if (*p == ':') {
        p++;
        val = 0;
        digits = 0;
        while (*p >= '0' && *p <= '9') {
            val = val * 10u + (uint32_t)(*p - '0');
            if (++digits > 5 || val > 65535) return -1;
            p++;
        }
        if (!digits || val == 0) return -1;
        *prt = val;
    }
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p) return -1;
    *ip = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
    return 0;
}

int room_join_parse(const char *text, uint32_t *ip_be, uint16_t *port, uint32_t *key,
                    const char **why)
{
    const char *dummy;
    if (!why) why = &dummy;
    *why = "";
    if (!text) { *why = "nothing entered"; return -1; }
    if (strchr(text, '.')) {
        uint32_t ip, prt;
        if (read_address(text, &ip, &prt) != 0) { *why = "not an address (a.b.c.d or a.b.c.d:port)"; return -1; }
        if (ip == 0 || ip == 0xFFFFFFFFu) { *why = "not an address"; return -1; }
        if (ip_be) *ip_be = ip_be_of(ip);
        if (port) *port = (uint16_t)prt;
        if (key) *key = 0;
        return 0;
    }
    return room_code_read(text, ip_be, port, key, why);
}
