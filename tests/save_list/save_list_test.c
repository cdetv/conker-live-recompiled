/*
 * save_list.c's test (to-do 322): made-up saves in a temporary folder (names,
 * values, progress, the frame's part, last played, the lowest free number,
 * delete with its backup copy, the Boss Run marker), then, when there are
 * any, copies of the test saves under _work (read only through a copy:
 * nothing is written next to them) with the game's tables from default.xbe.
 * Exit 0 = pass, 1 = fail; the _work part is skipped cleanly when absent.
 *
 *   save_list_test [--work <repo>\_work] [--game <extracted game dir>]
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "edit_save.h"
#include "save_list.h"

static int s_fail;

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); s_fail = 1; } } while (0)

/* ---- made-up game tables (an EsRead) ---------------------------------------- */

#define FAKE_NAMES 0x10000000u
#define FAKE_LISTS 0x20000000u

static int fake_bit_of(int c, int p)    /* part p of chapter c's checkpoint */
{
    return c * 20 + p;
}

static int fake_byte(uint32_t va, uint8_t *b)
{
    if (va >= 0x0074D00Cu && va < 0x0074D00Cu + ES_BITS * 8u) {
        const uint32_t i = (va - 0x0074D00Cu) / 8u, o = (va - 0x0074D00Cu) % 8u;
        const uint32_t p = FAKE_NAMES + i * 64u;
        *b = o < 4 ? (uint8_t)(p >> (8 * o)) : 0;
        return 1;
    }
    if (va >= FAKE_NAMES && va < FAKE_NAMES + ES_BITS * 64u) {
        const int i = (int)((va - FAKE_NAMES) / 64u), o = (int)((va - FAKE_NAMES) % 64u);
        char name[64];
        if (i == 181)
            strcpy(name, "FightTheAlienNoSuit");
        else if (i == 182)
            strcpy(name, "FightTheAlien");
        else if (i == 199)
            strcpy(name, "EndGameCutscene");
        else
            sprintf(name, "TestBit%d", i);
        *b = o < (int)strlen(name) ? (uint8_t)name[o] : 0;
        return 1;
    }
    if (va >= 0x0074CD68u && va < 0x0074CD68u + ES_CHAPTERS) {
        *b = (uint8_t)edit_save_parts((int)(va - 0x0074CD68u));
        return 1;
    }
    if (va >= 0x0074CD44u && va < 0x0074CD44u + ES_CHAPTERS * 4u) {
        const uint32_t c = (va - 0x0074CD44u) / 4u, o = (va - 0x0074CD44u) % 4u;
        *b = (uint8_t)((FAKE_LISTS + c * 0x100u) >> (8 * o));
        return 1;
    }
    if (va >= FAKE_LISTS && va < FAKE_LISTS + ES_CHAPTERS * 0x100u) {
        const uint32_t c = (va - FAKE_LISTS) / 0x100u, k = (va - FAKE_LISTS) % 0x100u;
        const uint32_t p = k / 4u, o = k % 4u;
        const uint32_t v = o < 2 ? 100u : (uint32_t)fake_bit_of((int)c, (int)p);
        *b = (uint8_t)(v >> (8 * (o & 1)));
        return 1;
    }
    return 0;
}

static int fake_read(uint32_t va, void *out, size_t n, void *ctx)
{
    (void)ctx;
    for (size_t i = 0; i < n; i++)
        if (!fake_byte(va + (uint32_t)i, (uint8_t *)out + i))
            return 0;
    return 1;
}

/* ---- made-up saves ----------------------------------------------------------- */

typedef struct {
    uint32_t key, type, value;
} Ent;

static int by_key(const void *a, const void *b)
{
    const Ent *x = (const Ent *)a, *y = (const Ent *)b;
    return x->key < y->key ? -1 : x->key > y->key;
}

static void write_meta(const char *dir, const char *name)
{
    char path[600];
    FILE *f;
    char text[128];
    snprintf(path, sizeof path, "%s\\SaveMeta.xbx", dir);
    snprintf(text, sizeof text, "Name=%s\r\n", name);
    f = fopen(path, "wb");
    for (const char *p = text; *p; p++) {
        fputc(*p, f);
        fputc(0, f);
    }
    fclose(f);
}

/* conker.bin with these values and the bits in set[] (-1 ends). Unsigned: the
 * list's reader doesn't check signatures. */
static void write_save(const char *dir, int money, int lives, int energy, int time_ms,
                       const int *set)
{
    static uint8_t d[ES_SAVE_SIZE];
    Ent e[ES_BITS + 8];
    int n = 0;
    char path[600];
    FILE *f;

    memset(d, 0, sizeof d);
    e[n++] = (Ent){ edit_save_key("Money"), 2, (uint32_t)money };
    e[n++] = (Ent){ edit_save_key("Lives"), 6, (uint32_t)lives };
    e[n++] = (Ent){ edit_save_key("StartingEnergy"), 6, (uint32_t)energy };
    e[n++] = (Ent){ edit_save_key("Time"), 2, (uint32_t)time_ms };
    e[n++] = (Ent){ edit_save_key("Level"), 6, 0x18 };
    e[n++] = (Ent){ edit_save_key("StartPoint"), 6, 0 };
    for (int i = 0; i < ES_BITS; i++) {
        char name[64];
        int on = 0;
        uint8_t b;
        for (int k = 0; k < 64 && fake_read(FAKE_NAMES + (uint32_t)i * 64u + (uint32_t)k,
                                            &b, 1, NULL); k++) {
            name[k] = (char)b;
            if (!b)
                break;
        }
        name[63] = 0;
        for (const int *s = set; *s >= 0; s++)
            if (*s == i)
                on = 1;
        e[n++] = (Ent){ edit_save_key(name), 1, (uint32_t)on };
    }
    qsort(e, (size_t)n, sizeof e[0], by_key);
    *(uint32_t *)d = ES_SAVE_SIZE;
    *(uint32_t *)(d + 4) = 8u + (uint32_t)n * 12u;
    *(uint32_t *)(d + 0x24) = (uint32_t)n;
    memcpy(d + 0x28, e, (size_t)n * 12u);
    snprintf(path, sizeof path, "%s\\conker.bin", dir);
    f = fopen(path, "wb");
    fwrite(d, 1, sizeof d, f);
    fclose(f);
}

static void make_save(const char *root, const char *folder, const char *name, int money,
                      int lives, int energy, int time_ms, const int *set)
{
    char dir[600];
    snprintf(dir, sizeof dir, "%s\\saves\\%s", root, folder);
    CreateDirectoryA(dir, NULL);
    write_meta(dir, name);
    if (set)
        write_save(dir, money, lives, energy, time_ms, set);
}

static void touch_later(const char *root, const char *folder, int seconds)
{
    char path[600];
    HANDLE h;
    FILETIME ft;
    ULARGE_INTEGER t;
    snprintf(path, sizeof path, "%s\\saves\\%s\\conker.bin", root, folder);
    h = CreateFileA(path, FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL);
    GetSystemTimeAsFileTime(&ft);
    t.LowPart = ft.dwLowDateTime;
    t.HighPart = ft.dwHighDateTime;
    t.QuadPart += (ULONGLONG)seconds * 10000000ull;
    ft.dwLowDateTime = t.LowPart;
    ft.dwHighDateTime = t.HighPart;
    SetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);
}

static void remove_tree(const char *dir)
{
    char pat[600], p[700];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, ".."))
                continue;
            snprintf(p, sizeof p, "%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                remove_tree(p);
            else
                DeleteFileA(p);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

static void made_up(const char *root)
{
    static const int none[] = { -1 };
    static const int some[] = { 0, 1, 20, 21, 22, -1 };         /* Hungover 1, Windy 1-3 */
    static const int more[] = { 0, 1, 20, 21, 40, 41, 42, 60, -1 };
    static const int fin[] = { 0, 1, 181, 182, -1 };
    char saves[600], err[600];
    SaveInfo s;
    int n;

    snprintf(saves, sizeof saves, "%s\\saves", root);
    CreateDirectoryA(root, NULL);
    CreateDirectoryA(saves, NULL);
    make_save(root, "Game1", "Game 1", 100, 5, 6, 61000, some);
    make_save(root, "Game2", "Spiel 2", 2500, 1, 3, 3600000, more);
    make_save(root, "Game5", "Game 5", 0, 4, 3, 5, none);
    make_save(root, "Game12", "Game 12", 7, 9, 6, 1000, some);
    make_save(root, "drop", "drop", 0, 0, 0, 0, NULL);          /* a multiplayer profile */
    make_save(root, "Spiel 7", "Spiel 7", 0, 0, 0, 0, none);   /* not a story name (> 3) */
    make_save(root, "Game2 - Copy", "Game 2", 1, 1, 1, 1, none);   /* loses to Game2 */
    CreateDirectoryA("x", NULL);
    touch_later(root, "Game5", 60);

    /* Names */
    CHECK(save_list_name_number("Game 1") == 1, "Game 1");
    CHECK(save_list_name_number("Game 12") == 12, "Game 12");
    CHECK(save_list_name_number("Partita 3") == 3, "Partita 3");
    CHECK(save_list_name_number("Juego 4") == 0, "Juego 4 is not a story name");
    CHECK(save_list_name_number("Game 0") == 0, "Game 0");
    CHECK(save_list_name_number("Game 01") == 0, "Game 01");
    CHECK(save_list_name_number("Game 1000") == 0, "Game 1000");
    CHECK(save_list_name_number("Game 1x") == 0, "Game 1x");
    CHECK(save_list_name_number("drop") == 0, "drop");

    save_list_init(root, fake_read, NULL);
    n = save_list_scan();
    CHECK(n == 4, "4 story saves, got %d", n);
    for (int i = 0; i < n && save_list_get(i, &s); i++)
        printf("  Game %d (%s, \"%s\"): ok %d $%d tails %d choc %d time %u ms, progress %d, "
               "part %d, 182 %d\n", s.number, s.folder, s.name, s.ok, s.money, s.tails,
               s.chocolate, s.time_ms, s.progress, s.shown, s.final_fight);
    CHECK(save_list_find(2, &s) && !strcmp(s.folder, "Game2") && s.money == 2500
          && s.tails == 0 && s.chocolate == 3 && s.time_ms == 3600000 && s.progress == 8,
          "Game 2's values");
    /* Parts: chapter 0 has bits 0..2 (part 1 = bit 0), chapter 1 starts at bit 20
     * (its parts after Hungover's 3: part 4 = bit 20), chapter 2 at 40 (part 12),
     * chapter 3 at 60 (part 21). The last set: bit 60 = part 21. */
    CHECK(s.shown == 21, "Game 2's frame part 21, got %d", s.shown);
    CHECK(save_list_find(1, &s) && s.shown == 6 && s.tails == 4, "Game 1's part 6 (bit 22), "
          "got %d", s.shown);
    CHECK(save_list_find(5, &s) && s.progress == 0 && s.shown == 1, "Game 5 empty");
    CHECK(save_list_find(12, &s) && s.number == 12, "Game 12");
    CHECK(!save_list_find(7, NULL), "Spiel 7 is no story save");
    CHECK(save_list_last_played() == 5, "last played Game 5, got %d", save_list_last_played());
    CHECK(save_list_best() == 2, "best Game 2, got %d", save_list_best());
    CHECK(save_list_next_free() == 3, "next free 3, got %d", save_list_next_free());
    CHECK(!save_list_story_finished(), "not finished yet");

    /* A finished save: the marker is written and stays after a delete. */
    make_save(root, "Game3", "Game 3", 1, 2, 6, 9, fin);
    n = save_list_scan();
    CHECK(n == 5 && save_list_next_free() == 4, "5 saves, next 4 (got %d, %d)", n,
          save_list_next_free());
    CHECK(save_list_find(3, &s) && s.final_fight && s.no_suit && !s.ending, "Game 3's bits");
    CHECK(save_list_story_finished(), "finished");
    CHECK(!save_list_delete(3, err, sizeof err), "delete Game 3: %s", err);
    {
        char p[700];
        snprintf(p, sizeof p, "%s\\conker.bin", err);
        CHECK(GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES, "backup copy at %s", err);
        snprintf(p, sizeof p, "%s\\saves\\Game3", root);
        CHECK(GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES, "Game3 folder gone");
    }
    CHECK(save_list_count() == 4 && save_list_next_free() == 3, "after the delete");
    save_list_init(root, fake_read, NULL);     /* as a new start */
    save_list_scan();
    CHECK(save_list_story_finished(), "still unlocked after the delete (marker)");
    CHECK(save_list_delete(9, err, sizeof err) != 0, "no Game 9 to delete");

    /* Cache: a changed file is read again. */
    make_save(root, "Game5", "Game 5", 77, 4, 3, 5, none);
    touch_later(root, "Game5", 120);
    save_list_scan();
    CHECK(save_list_find(5, &s) && s.money == 77, "Game 5 read again ($%d)", s.money);
    remove_tree(root);
}

/* ---- the test saves under _work ----------------------------------------------- */

typedef struct {
    uint8_t *data;
    size_t size;
} Xbe;

static int load_xbe(const char *game, EsXbe *x)
{
    char path[600];
    FILE *f;
    long n;
    snprintf(path, sizeof path, "%s\\default.xbe", game);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    x->data = malloc((size_t)n);
    x->size = fread((void *)x->data, 1, (size_t)n, f);
    fclose(f);
    return x->size == (size_t)n;
}

static int s_found;

static void copy_saves(const char *from_saves, const char *to_saves)
{
    char pat[600], a[700], b[700], fa[800], fb[800];
    WIN32_FIND_DATAA fd, fe;
    HANDLE h, k;
    snprintf(pat, sizeof pat, "%s\\*", from_saves);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    CreateDirectoryA(to_saves, NULL);
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
        snprintf(a, sizeof a, "%s\\%s", from_saves, fd.cFileName);
        snprintf(b, sizeof b, "%s\\%s", to_saves, fd.cFileName);
        CreateDirectoryA(b, NULL);
        snprintf(pat, sizeof pat, "%s\\*", a);
        k = FindFirstFileA(pat, &fe);
        if (k == INVALID_HANDLE_VALUE)
            continue;
        do {
            if (fe.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            snprintf(fa, sizeof fa, "%s\\%s", a, fe.cFileName);
            snprintf(fb, sizeof fb, "%s\\%s", b, fe.cFileName);
            CopyFileA(fa, fb, FALSE);
        } while (FindNextFileA(k, &fe));
        FindClose(k);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static void work_saves(const char *work, const char *tmp, EsRead rd, void *ctx)
{
    char pat[600], saves[700], root[700], to[800];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int k = 0;

    snprintf(pat, sizeof pat, "%s\\*", work);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        SaveInfo s;
        int n;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
        snprintf(saves, sizeof saves, "%s\\%s\\saves", work, fd.cFileName);
        if (GetFileAttributesA(saves) == INVALID_FILE_ATTRIBUTES)
            continue;
        snprintf(root, sizeof root, "%s\\w%d", tmp, k++);
        CreateDirectoryA(root, NULL);
        snprintf(to, sizeof to, "%s\\saves", root);
        copy_saves(saves, to);
        save_list_init(root, rd, ctx);
        n = save_list_scan();
        printf("%s: %d story save(s), last played %d, best %d, next free %d, finished %d\n",
               fd.cFileName, n, save_list_last_played(), save_list_best(),
               save_list_next_free(), save_list_story_finished());
        for (int i = 0; i < n && save_list_get(i, &s); i++) {
            printf("  Game %d (\"%s\"): $%d tails %d choc %d time %02u:%02u:%02u, progress %d "
                   "(last %d), part %d, bits 181 %d 182 %d 199 %d\n", s.number, s.name,
                   s.money, s.tails, s.chocolate, s.time_ms / 3600000u,
                   s.time_ms / 60000u % 60u, s.time_ms / 1000u % 60u, s.progress, s.last_bit,
                   s.shown, s.no_suit, s.final_fight, s.ending);
            CHECK(s.ok, "%s Game %d read", fd.cFileName, s.number);
            CHECK(s.lives >= 1 && s.lives <= 99 && s.chocolate >= 1 && s.chocolate <= 6,
                  "%s Game %d: lives %d chocolate %d", fd.cFileName, s.number, s.lives,
                  s.chocolate);
            if (rd)
                CHECK(s.shown >= 1 && s.shown <= 62 && (s.progress > 0 || s.shown == 1),
                      "%s Game %d: part %d", fd.cFileName, s.number, s.shown);
            s_found++;
        }
        remove_tree(root);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

int main(int argc, char **argv)
{
    char tmp[MAX_PATH], root[MAX_PATH];
    const char *work = NULL, *game = getenv("CONKER_GAME_DIR");
    EsXbe x = { 0 };

    for (int i = 1; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--work"))
            work = argv[++i];
        else if (!strcmp(argv[i], "--game"))
            game = argv[++i];
    }
    GetTempPathA(MAX_PATH, tmp);
    snprintf(root, sizeof root, "%ssave-list-test-%lu", tmp, GetCurrentProcessId());
    made_up(root);
    printf("made-up saves: %s\n", s_fail ? "FAIL" : "pass");

    if (work && GetFileAttributesA(work) != INVALID_FILE_ATTRIBUTES) {
        const int have = game && *game && load_xbe(game, &x);
        CreateDirectoryA(root, NULL);
        if (!have)
            printf("no default.xbe (--game): progress and parts not checked\n");
        work_saves(work, root, have ? edit_save_xbe_read : NULL, have ? &x : NULL);
        remove_tree(root);
        printf("_work saves: %d read\n", s_found);
    } else {
        printf("no _work folder given or found: its saves skipped\n");
    }
    if (s_fail) {
        printf("FAIL\n");
        return 1;
    }
    printf("PASS\n");
    return 0;
}
