/**
 * SipHash-2-4 for the proof of who sent each datagram (to-do 382). See net_proof.h.
 *
 * From "SipHash: a fast short-input PRF" (Aumasson, Bernstein, 2012): the state v0..v3 starts as the four
 * constants XOR'd with the key's two halves; each 8-byte word of the message is XOR'd into v3, two rounds,
 * XOR'd into v0; the last word holds the message's remaining bytes and its length (mod 256) in the top byte;
 * then 0xFF into v2 and four rounds; the hash is v0 ^ v1 ^ v2 ^ v3.
 */
#include "net_proof.h"

static uint64_t le64(const uint8_t *p)
{
    return (uint64_t)p[0] | (uint64_t)p[1] << 8 | (uint64_t)p[2] << 16 | (uint64_t)p[3] << 24
           | (uint64_t)p[4] << 32 | (uint64_t)p[5] << 40 | (uint64_t)p[6] << 48 | (uint64_t)p[7] << 56;
}

#define ROTL(x, b) (uint64_t)(((x) << (b)) | ((x) >> (64 - (b))))

#define SIPROUND                                                                                    \
    do {                                                                                            \
        v0 += v1; v1 = ROTL(v1, 13); v1 ^= v0; v0 = ROTL(v0, 32);                                   \
        v2 += v3; v3 = ROTL(v3, 16); v3 ^= v2;                                                      \
        v0 += v3; v3 = ROTL(v3, 21); v3 ^= v0;                                                      \
        v2 += v1; v1 = ROTL(v1, 17); v1 ^= v2; v2 = ROTL(v2, 32);                                   \
    } while (0)

uint64_t net_proof_siphash(const uint8_t key[NET_PROOF_KEY], const uint8_t *m, size_t n)
{
    uint64_t k0 = le64(key), k1 = le64(key + 8);
    uint64_t v0 = 0x736f6d6570736575ull ^ k0;   /* "somepseudorandomlygeneratedbytes" */
    uint64_t v1 = 0x646f72616e646f6dull ^ k1;
    uint64_t v2 = 0x6c7967656e657261ull ^ k0;
    uint64_t v3 = 0x7465646279746573ull ^ k1;
    uint64_t b = (uint64_t)n << 56, w;
    size_t i, whole = n - n % 8;

    for (i = 0; i < whole; i += 8) {
        w = le64(m + i);
        v3 ^= w;
        SIPROUND;
        SIPROUND;
        v0 ^= w;
    }
    switch (n & 7) {
    case 7: b |= (uint64_t)m[i + 6] << 48; /* fall through */
    case 6: b |= (uint64_t)m[i + 5] << 40; /* fall through */
    case 5: b |= (uint64_t)m[i + 4] << 32; /* fall through */
    case 4: b |= (uint64_t)m[i + 3] << 24; /* fall through */
    case 3: b |= (uint64_t)m[i + 2] << 16; /* fall through */
    case 2: b |= (uint64_t)m[i + 1] << 8;  /* fall through */
    case 1: b |= (uint64_t)m[i];           /* fall through */
    default: break;
    }
    v3 ^= b;
    SIPROUND;
    SIPROUND;
    v0 ^= b;
    v2 ^= 0xff;
    SIPROUND;
    SIPROUND;
    SIPROUND;
    SIPROUND;
    return v0 ^ v1 ^ v2 ^ v3;
}

void net_proof_tag(const uint8_t key[NET_PROOF_KEY], const uint8_t *m, size_t n, uint8_t out[NET_PROOF_TAG])
{
    uint64_t h = net_proof_siphash(key, m, n);
    int k;
    for (k = 0; k < NET_PROOF_TAG; k++)
        out[k] = (uint8_t)(h >> (8 * k));
}

int net_proof_check(const uint8_t key[NET_PROOF_KEY], const uint8_t *m, size_t n, const uint8_t tag[NET_PROOF_TAG])
{
    uint8_t want[NET_PROOF_TAG], diff = 0;
    int k;
    net_proof_tag(key, m, n, want);
    for (k = 0; k < NET_PROOF_TAG; k++)
        diff |= (uint8_t)(want[k] ^ tag[k]);
    return diff == 0;
}
