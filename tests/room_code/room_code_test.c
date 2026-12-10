/* Room code test (to-do 66, MP-5; number codes since 2026-12-02): round trip, separators,
 * addresses, rejections. Usage: room_code_test   (exit code 0 = all passed) */
#include "room_code.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail;

#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t g_rng = 0x1234567887654321ull;
static uint32_t rnd(void)
{
    g_rng = g_rng * 6364136223846793005ull + 1442695040888963407ull;
    return (uint32_t)(g_rng >> 33) ^ (uint32_t)(g_rng >> 7);
}

static uint32_t ip_from(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    uint8_t v[4] = { a, b, c, d };
    uint32_t r;
    memcpy(&r, v, 4);
    return r;
}

static int count_digits(const char *s)
{
    int n = 0;
    for (; *s; s++) if (*s >= '0' && *s <= '9') n++;
    return n;
}

static void round_trip(void)
{
    for (int i = 0; i < 20000; i++) {
        uint32_t ip = rnd();
        uint32_t key = 1 + rnd() % ROOM_KEY_MAX;
        uint16_t port = (uint16_t)(rnd() % 3 == 0 ? 0 : rnd());
        char code[ROOM_CODE_MAX_LEN];
        uint32_t ip2 = 0, key2 = 0;
        uint16_t port2 = 0;
        const char *why = NULL;
        int ok = room_code_make(ip, port, key, code, sizeof code) == 0 &&
                 room_code_read(code, &ip2, &port2, &key2, &why) == 0;
        int plain = port == 0 || port == 3074;
        uint16_t want = plain ? 3074 : port;
        CHECK(ok && ip2 == ip && key2 == key && port2 == want, "round trip %u %u %u -> %s (%s)", ip, port, key, code, why);
        CHECK(count_digits(code) == (plain ? 16 : 21) && strlen(code) == (plain ? 19u : 25u), "length of %s", code);
        /* The Join box path gives the same. */
        CHECK(room_join_parse(code, &ip2, &port2, &key2, &why) == 0 && ip2 == ip && key2 == key, "join parse %s", code);
    }
}

static void formats(void)
{
    char code[ROOM_CODE_MAX_LEN];
    CHECK(room_code_make(ip_from(203, 0, 113, 7), 0, 4321, code, sizeof code) == 0, "make");
    printf("example: %s\n", code);
    CHECK(code[4] == '-' && code[9] == '-' && code[14] == '-', "groups of four: %s", code);
    CHECK(room_code_make(ip_from(203, 0, 113, 7), 4000, 4321, code, sizeof code) == 0, "make port");
    printf("example with a port: %s\n", code);
    CHECK(code[19] == '-' && strlen(code) == 25, "4-4-4-4-5: %s", code);
    CHECK(room_code_make(ip_from(203, 0, 113, 7), 4000, 4321, code, 25) != 0, "small buffer refused (port)");
    CHECK(room_code_make(ip_from(203, 0, 113, 7), 0, 4321, code, 19) != 0, "small buffer refused");
}

static void readers(void)
{
    uint32_t ip = ip_from(203, 0, 113, 7), key = 5000, ip2, key2;
    uint16_t port2;
    const char *why;
    char code[ROOM_CODE_MAX_LEN], loose[64];
    CHECK(room_code_make(ip, 0, key, code, sizeof code) == 0, "make");

    /* Spaces instead of dashes, none at all, padding and a line end (pasted). */
    int n = 0;
    for (const char *p = code; *p; p++) loose[n++] = *p == '-' ? ' ' : *p;
    loose[n] = 0;
    CHECK(room_code_read(loose, &ip2, &port2, &key2, &why) == 0 && ip2 == ip && key2 == key && port2 == 3074, "spaces: %s", why);
    n = 0;
    for (const char *p = code; *p; p++) if (*p != '-') loose[n++] = *p;
    loose[n] = 0;
    CHECK(room_code_read(loose, &ip2, &port2, &key2, &why) == 0 && ip2 == ip, "no separators: %s", why);
    snprintf(loose, sizeof loose, "  %s\r\n", code);
    CHECK(room_join_parse(loose, &ip2, &port2, &key2, &why) == 0 && ip2 == ip, "pasted with spaces and a line end: %s", why);

    /* Every single-digit change is caught (or, at most rarely, reads as another valid code). */
    int changed = 0, caught = 0;
    for (int i = 0; code[i]; i++) {
        if (code[i] == '-') continue;
        for (char d = '0'; d <= '9'; d++) {
            if (d == code[i]) continue;
            char bad[ROOM_CODE_MAX_LEN];
            strcpy(bad, code);
            bad[i] = d;
            changed++;
            if (room_code_read(bad, &ip2, &port2, &key2, &why) != 0) caught++;
        }
    }
    CHECK(caught >= changed - changed / 50, "one wrong digit caught %d of %d", caught, changed);
    printf("one wrong digit caught: %d of %d\n", caught, changed);

    /* Two digits swapped. */
    char sw[ROOM_CODE_MAX_LEN];
    strcpy(sw, code);
    char t = sw[0]; sw[0] = sw[1]; sw[1] = t;
    if (sw[0] != sw[1])
        CHECK(room_code_read(sw, &ip2, &port2, &key2, &why) != 0, "swapped digits caught");

    /* Rejections. */
    CHECK(room_code_read("", &ip2, &port2, &key2, &why) != 0 && strstr(why, "digits"), "empty: %s", why);
    CHECK(room_code_read("1234-5678", &ip2, &port2, &key2, &why) != 0 && strstr(why, "digits"), "short: %s", why);
    strcpy(loose, code);
    strcat(loose, "1");
    CHECK(room_code_read(loose, &ip2, &port2, &key2, &why) != 0, "17 digits: %s", why);
    CHECK(room_code_read("acorn-bacon-cider-dodge-eagle-fable", &ip2, &port2, &key2, &why) != 0 && strstr(why, "not a room code"), "words: %s", why);
    CHECK(room_code_make(ip, 0, 0, code, sizeof code) != 0, "key 0 refused");
    CHECK(room_code_make(ip, 0, ROOM_KEY_MAX + 1, code, sizeof code) != 0, "key too big refused");
    CHECK(room_code_make(ip, 0, ROOM_KEY_MAX, code, sizeof code) == 0, "largest key");
}

static void addresses(void)
{
    uint32_t ip2, key2;
    uint16_t port2;
    const char *why;
    CHECK(room_join_parse("100.64.1.2", &ip2, &port2, &key2, &why) == 0 && ip2 == ip_from(100, 64, 1, 2) && port2 == 3074 && key2 == 0, "plain address: %s", why);
    CHECK(room_join_parse(" 192.168.0.20:3075 ", &ip2, &port2, &key2, &why) == 0 && ip2 == ip_from(192, 168, 0, 20) && port2 == 3075, "address and port: %s", why);
    CHECK(room_join_parse("256.1.1.1", &ip2, &port2, &key2, &why) != 0, "256 refused");
    CHECK(room_join_parse("1.2.3", &ip2, &port2, &key2, &why) != 0, "three parts refused");
    CHECK(room_join_parse("1.2.3.4.5", &ip2, &port2, &key2, &why) != 0, "five parts refused");
    CHECK(room_join_parse("1.2.3.4:", &ip2, &port2, &key2, &why) != 0, "empty port refused");
    CHECK(room_join_parse("1.2.3.4:70000", &ip2, &port2, &key2, &why) != 0, "big port refused");
    CHECK(room_join_parse("1.2.3.4:0", &ip2, &port2, &key2, &why) != 0, "port 0 refused");
    CHECK(room_join_parse("0.0.0.0", &ip2, &port2, &key2, &why) != 0, "0.0.0.0 refused");
    CHECK(room_join_parse("host.example", &ip2, &port2, &key2, &why) != 0, "names refused");
    CHECK(room_join_parse(NULL, &ip2, &port2, &key2, &why) != 0, "NULL refused");
}

/* "room_code_test --make <a.b.c.d> <port> <key>": print that code (the online Join's test routes). */
static int make_one(char **argv)
{
    unsigned a, b, c, d;
    char code[ROOM_CODE_MAX_LEN];
    if (sscanf(argv[2], "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255
        || room_code_make(ip_from((uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d),
                          (uint16_t)atoi(argv[3]), (uint32_t)atoi(argv[4]), code, sizeof code) != 0) {
        fprintf(stderr, "usage: room_code_test --make <a.b.c.d> <port> <key 1-%u>\n", ROOM_KEY_MAX);
        return 2;
    }
    printf("%s\n", code);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "--make"))
        return make_one(argv);
    round_trip();
    formats();
    readers();
    addresses();
    printf("room_code_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
