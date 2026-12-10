/* To-do 408: does D3DCompile itself crash when several threads compile the toolkit's combiner shader at once? It
 * looked so on 2026-12-08 (below), but NO: on 2026-12-09 ten separate one-thread processes (trials.ps1 mode procs, the
 * same load) crashed as often (13 of 40 processes in four one-minute trials) and a lock did not stop it (2 of 4): the
 * crash rate follows the load, not the threads. It is the PC's RAM (the blue screens' corrupted page-table entry reads
 * 0x80000000, the compiler's crashes 0x80000000 / 0x8000000C: the same flipped bit); the lock was dropped (the user:
 * "Drop the lock"). Kept as a load test for the new RAM: no crash in nolock or procs = the RAM is fine.
 * Each thread builds a source as nv2a_draw_d3d11.c's ps_spec_source does (the K_ defines of a setup, then s_hlsl)
 * and compiles it (entry ps, ps_4_0, optimization level 3), again and again. The setups: a ps_setups.bin from a test
 * copy's shader cache (keys=; the real ones: random setups compile in ~25 ms and never crashed), else random.
 *   stress_d3dcompile <threads> <seconds> [pre] [lock|lockall] [say] [keys=<ps_setups.bin>]
 *     pre      D3DPreprocess first, as compile_src_ex names its cache file
 *     lock     one global lock around the preprocess and the compile; lockall: the blobs' release inside it too
 *     say      print each setup's number before its compile (one thread: which setup)
 * Prints the compiles done every 10 s; a crash ends the process (exit 0xC0000005). Build: build.cmd (a VS x64 shell
 * is set up there); trials: trials.ps1 -Modes nolock,procs,lockall -Trials 4 -Seconds 60.
 * Seen 2026-12-08: 10 threads, no lock 7 of 8 one-minute trials crashed (two within 10 s); a lock around the compile 0
 * of 8 (one more run crashed with the blobs released outside it); one thread 0 in 2,165 compiles. A lock lowers the
 * load too, which is why it seemed to help. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nv2a_draw_d3d11_hlsl.h"

static volatile LONG s_done, s_failed, s_stop;
static int s_lock, s_pre;
static CRITICAL_SECTION s_cs;

static uint32_t rnd(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s;
}

typedef struct {
    uint32_t bound, prog, clip, ctrl, fin[2], icw[8][4];
} PsKey;                                /* nv2a_draw_d3d11.c's */
static PsKey *s_keys;
static int s_nkeys;
static volatile LONG s_next;

/* ps_spec_source exactly, for a real setup from a ps_setups.bin */
static char *source_key(const PsKey *k)
{
    size_t n = sizeof s_hlsl + 1024;
    char *src = (char *)malloc(n);
    int at, s;
    if (!src)
        return NULL;
    at = snprintf(src, n,
                  "#define PS_SPEC\n#define K_PATH 2u\n#define K_BOUND 0x%Xu\n"
                  "#define K_PROG 0x%Xu\n#define K_CLIP 0x%Xu\n"
                  "#define K_CTRL 0x%Xu\n#define K_FIN uint2(0x%Xu, 0x%Xu)\n"
                  "#define K_LOOP [unroll]\n#define K_ICW(s) k_icw[s]\n"
                  "static const uint4 k_icw[8] = {", k->bound, k->prog, k->clip, k->ctrl, k->fin[0], k->fin[1]);
    for (s = 0; s < 8; s++)
        at += snprintf(src + at, n - at, "%suint4(0x%Xu, 0x%Xu, 0x%Xu, 0x%Xu)", s ? ", " : "", k->icw[s][0],
                       k->icw[s][1], k->icw[s][2], k->icw[s][3]);
    at += snprintf(src + at, n - at, "};\n");
    memcpy(src + at, s_hlsl, sizeof s_hlsl);
    return src;
}

static int s_say;                       /* "say": print each setup's number before its compile */

static char *source(uint32_t *seed)
{
    if (s_nkeys) {
        uint32_t i = (uint32_t)InterlockedIncrement(&s_next) % (uint32_t)s_nkeys;
        if (s_say) {
            printf("setup %u\n", i);
            fflush(stdout);
        }
        return source_key(&s_keys[i]);
    }
    {
    size_t n = sizeof s_hlsl + 1024;
    char *src = (char *)malloc(n);
    uint32_t stages = 1 + rnd(seed) % 8, prog = 0, st;
    int at, s;
    if (!src)
        return NULL;
    for (st = 0; st < 4; st++)
        prog |= (rnd(seed) % 20) << (st * 5);
    at = snprintf(src, n,
                  "#define PS_SPEC\n#define K_PATH 2u\n#define K_BOUND 0x%Xu\n"
                  "#define K_PROG 0x%Xu\n#define K_CLIP 0x%Xu\n"
                  "#define K_CTRL 0x%Xu\n#define K_FIN uint2(0x%Xu, 0x%Xu)\n"
                  "#define K_LOOP [unroll]\n#define K_ICW(s) k_icw[s]\n"
                  "static const uint4 k_icw[8] = {", rnd(seed) & 0xFFFF, prog, 0u,
                  stages | (rnd(seed) & 0xFFFFFF00u), rnd(seed), rnd(seed));
    for (s = 0; s < 8; s++)
        at += snprintf(src + at, n - at, "%suint4(0x%Xu, 0x%Xu, 0x%Xu, 0x%Xu)", s ? ", " : "", rnd(seed),
                       rnd(seed), rnd(seed), rnd(seed));
    at += snprintf(src + at, n - at, "};\n");
    memcpy(src + at, s_hlsl, sizeof s_hlsl);
    return src;
    }
}

static DWORD WINAPI worker(LPVOID arg)
{
    uint32_t seed = 0x9E3779B9u * (uint32_t)(uintptr_t)arg + 12345u;
    while (!s_stop) {
        ID3DBlob *code = NULL, *err = NULL;
        char *src = source(&seed);
        HRESULT hr;
        if (!src)
            continue;
        if (s_lock)
            EnterCriticalSection(&s_cs);
        if (s_pre) {                    /* as compile_src_ex: the cache name from the preprocessed text first */
            ID3DBlob *out = NULL, *perr = NULL;
            D3DPreprocess(src, strlen(src), "stress", NULL, NULL, &out, &perr);
            if (out)
                out->lpVtbl->Release(out);
            if (perr)
                perr->lpVtbl->Release(perr);
        }
        hr = D3DCompile(src, strlen(src), "stress", NULL, NULL, "ps", "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        &code, &err);
        if (s_lock == 1)
            LeaveCriticalSection(&s_cs);
        if (FAILED(hr))
            InterlockedIncrement(&s_failed);
        if (code)
            code->lpVtbl->Release(code);
        if (err)
            err->lpVtbl->Release(err);
        if (s_lock == 2)                /* lockall: the blobs' release inside the lock too */
            LeaveCriticalSection(&s_cs);
        free(src);
        InterlockedIncrement(&s_done);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 10, secs = argc > 2 ? atoi(argv[2]) : 120, i, t;
    HANDLE th[64];
    for (i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "lock"))
            s_lock = 1;
        if (!strcmp(argv[i], "lockall"))
            s_lock = 2;
        if (!strcmp(argv[i], "pre"))
            s_pre = 1;
        if (!strcmp(argv[i], "say"))
            s_say = 1;
        if (!strncmp(argv[i], "keys=", 5)) {     /* a ps_setups.bin: its real setups, in turn */
            FILE *f = fopen(argv[i] + 5, "rb");
            uint32_t hdr[2];
            if (f && fread(hdr, sizeof hdr, 1, f) == 1 && hdr[1] == sizeof(PsKey)) {
                s_keys = (PsKey *)malloc(4096 * sizeof(PsKey));
                while (s_nkeys < 4096 && fread(&s_keys[s_nkeys], sizeof(PsKey), 1, f) == 1)
                    s_nkeys++;
            }
            if (f)
                fclose(f);
            printf("%d real setups from %s\n", s_nkeys, argv[i] + 5);
        }
    }
    InitializeCriticalSection(&s_cs);
    if (n < 1 || n > 64)
        n = 10;
    printf("%d threads, %d s, %s\n", n, secs, s_lock ? "one lock around D3DCompile" : "no lock");
    fflush(stdout);
    for (i = 0; i < n; i++)
        th[i] = CreateThread(NULL, 0, worker, (LPVOID)(uintptr_t)(i + 1), 0, NULL);
    for (t = 0; t < secs; t += 10) {
        Sleep(10000);
        printf("t=%3d s: %ld compiles (%ld failed)\n", t + 10, s_done, s_failed);
        fflush(stdout);
    }
    s_stop = 1;
    WaitForMultipleObjects((DWORD)n, th, TRUE, 120000);
    printf("done: %ld compiles (%ld failed), no crash\n", s_done, s_failed);
    return 0;
}
