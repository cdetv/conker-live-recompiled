/* Proof of who sent each datagram (to-do 382): src/net_proof.c alone, no game.
 * SipHash-2-4 against the 64 test vectors of the paper's reference code (key 00..0f, message i bytes 00..i-1,
 * i = 0..63; the hash's 8 bytes little-endian, as the reference prints them). The list was made with OpenSSL 3.5's
 * own SipHash (`openssl mac -macopt hexkey:000102030405060708090a0b0c0d0e0f -macopt size:8 SIPHASH`), an
 * independent implementation; vectors 0 and 15 are also in the paper (726fdb47dd0e0e31, a129ca6149be45e5).
 * Then the tag helpers: a tag checks, any flipped bit (message, key or tag) fails. */
#include <stdio.h>
#include <string.h>

#include "net_proof.h"

static const char *const s_vec[64] = {
    "310E0EDD47DB6F72", "FD67DC93C539F874", "5A4FA9D909806C0D", "2D7EFBD796666785",
    "B7877127E09427CF", "8DA699CD64557618", "CEE3FE586E46C9CB", "37D1018BF50002AB",
    "6224939A79F5F593", "B0E4A90BDF82009E", "F3B9DD94C5BB5D7A", "A7AD6B22462FB3F4",
    "FBE50E86BC8F1E75", "903D84C02756EA14", "EEF27A8E90CA23F7", "E545BE4961CA29A1",
    "DB9BC2577FCC2A3F", "9447BE2CF5E99A69", "9CD38D96F0B3C14B", "BD6179A71DC96DBB",
    "98EEA21AF25CD6BE", "C7673B2EB0CBF2D0", "883EA3E395675393", "C8CE5CCD8C030CA8",
    "94AF49F6C650ADB8", "EAB8858ADE92E1BC", "F315BB5BB835D817", "ADCF6B0763612E2F",
    "A5C91DA7ACAA4DDE", "716595876650A2A6", "28EF495C53A387AD", "42C341D8FA92D832",
    "CE7CF2722F512771", "E37859F94623F3A7", "381205BB1AB0E012", "AE97A10FD434E015",
    "B4A31508BEFF4D31", "81396229F0907902", "4D0CF49EE5D4DCCA", "5C73336A76D8BF9A",
    "D0A704536BA93E0E", "925958FCD6420CAD", "A915C29BC8067318", "952B79F3BC0AA6D4",
    "F21DF2E41D4535F9", "87577519048F53A9", "10A56CF5DFCD9ADB", "EB75095CCD986CD0",
    "51A9CB9ECBA312E6", "96AFADFC2CE666C7", "72FE52975A4364EE", "5A1645B276D592A1",
    "B274CB8EBF87870A", "6F9BB4203DE7B381", "EAECB2A30B22A87F", "9924A43CC1315724",
    "BD838D3AAFBF8DB7", "0B1A2A3265D51AEA", "135079A3231CE660", "932B2846E4D70666",
    "E1915F5CB1ECA46C", "F325965CA16D629F", "575FF28E60381BE5", "724506EB4C328A95",
};

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c - 'a' + 10;
}

int main(void)
{
    uint8_t key[NET_PROOF_KEY], msg[64], tag[NET_PROOF_TAG], want[NET_PROOF_TAG];
    int i, k, bad = 0;

    for (i = 0; i < NET_PROOF_KEY; i++)
        key[i] = (uint8_t)i;
    for (i = 0; i < 64; i++)
        msg[i] = (uint8_t)i;
    for (i = 0; i < 64; i++) {
        for (k = 0; k < NET_PROOF_TAG; k++)
            want[k] = (uint8_t)(hexval(s_vec[i][2 * k]) << 4 | hexval(s_vec[i][2 * k + 1]));
        net_proof_tag(key, msg, (size_t)i, tag);
        if (memcmp(tag, want, NET_PROOF_TAG)) {
            printf("FAIL: vector %d (%d bytes)\n", i, i);
            bad++;
        }
        if (!net_proof_check(key, msg, (size_t)i, want)) {
            printf("FAIL: check of vector %d\n", i);
            bad++;
        }
    }
    if (net_proof_siphash(key, msg, 15) != 0xa129ca6149be45e5ull) {
        printf("FAIL: the paper's 15-byte example\n");
        bad++;
    }

    /* flipped bits: in the message, the key and the tag */
    net_proof_tag(key, msg, 40, tag);
    for (i = 0; i < 40 * 8; i++) {
        msg[i / 8] ^= (uint8_t)(1u << (i % 8));
        if (net_proof_check(key, msg, 40, tag)) {
            printf("FAIL: message bit %d flipped still checks\n", i);
            bad++;
        }
        msg[i / 8] ^= (uint8_t)(1u << (i % 8));
    }
    for (i = 0; i < NET_PROOF_KEY * 8; i++) {
        key[i / 8] ^= (uint8_t)(1u << (i % 8));
        if (net_proof_check(key, msg, 40, tag)) {
            printf("FAIL: key bit %d flipped still checks\n", i);
            bad++;
        }
        key[i / 8] ^= (uint8_t)(1u << (i % 8));
    }
    for (i = 0; i < NET_PROOF_TAG * 8; i++) {
        tag[i / 8] ^= (uint8_t)(1u << (i % 8));
        if (net_proof_check(key, msg, 40, tag)) {
            printf("FAIL: tag bit %d flipped still checks\n", i);
            bad++;
        }
        tag[i / 8] ^= (uint8_t)(1u << (i % 8));
    }
    if (!net_proof_check(key, msg, 40, tag)) {
        printf("FAIL: the tag no longer checks\n");
        bad++;
    }

    printf(bad ? "net_proof: %d failure(s)\n" : "net_proof: PASS (64 vectors, flipped bits)\n", bad);
    return bad ? 1 : 0;
}
