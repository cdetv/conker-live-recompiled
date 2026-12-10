/**
 * Proof of who sent each datagram (network safety step 5, to-do 382; docs/research/mp/net-security-plan.md).
 * SipHash-2-4 (Aumasson and Bernstein, 2012), written from the paper's description: a 64-bit keyed hash with a
 * 128-bit key. src/net_xnet.c puts its 8 bytes after each datagram it sends to a peer it shares a key with.
 * No game state; tests/net_proof checks it against the paper's test vectors.
 */
#ifndef NET_PROOF_H
#define NET_PROOF_H

#include <stddef.h>
#include <stdint.h>

#define NET_PROOF_KEY   16
#define NET_PROOF_TAG   8

#ifdef __cplusplus
extern "C" {
#endif

/* SipHash-2-4 of m[0..n) under key (16 bytes, read little-endian as the paper does). */
uint64_t net_proof_siphash(const uint8_t key[NET_PROOF_KEY], const uint8_t *m, size_t n);

/* The 8-byte tag of m[0..n) (the hash, little-endian) into out. */
void net_proof_tag(const uint8_t key[NET_PROOF_KEY], const uint8_t *m, size_t n, uint8_t out[NET_PROOF_TAG]);

/* 1 = tag is the tag of m[0..n) under key (compared in constant time). */
int net_proof_check(const uint8_t key[NET_PROOF_KEY], const uint8_t *m, size_t n, const uint8_t tag[NET_PROOF_TAG]);

#ifdef __cplusplus
}
#endif

#endif
