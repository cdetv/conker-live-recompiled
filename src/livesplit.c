/*
 * LiveSplit support (to-do 506, 1.2.0; Claude 2026-12-21, approved the same day: "I basically want everything you
 * listed"; overnight research 2026-12-22, docs/research/leads-1.2.0/speed-speedrun-pads.md 506).
 *
 * For speedrunners: with F2 Display > On screen > Speedrun Timer's "LiveSplit" on (livesplit, off by default), the
 * speedrun timer (speedrun.c) drives LiveSplit, the splits program most runners use, through its named pipe
 * \\.\pipe\LiveSplit, which LiveSplit keeps open while it runs (no setting there; its TCP / WebSocket server is not
 * used). Its own commands, one a line: a new game sends reset, starttimer, pausegametime and setgametime 0; then
 * game time is set from the timer's total ten times a second (our loads happen inside one blocked call, so LiveSplit's
 * game time follows ours instead of being paused around them: the time LiveSplit shows is the timer's own, loads and,
 * with Time cutscenes off, cutscenes left out); a new chapter part sends the time, then split. Nothing installed or
 * shipped by us; nothing read back (no command that answers).
 *
 * A thread of its own sends: the game thread only queues lines, so a missing or slow LiveSplit never holds a frame.
 * Not there: tried again every 2 s, quietly after the first log line. Windows only (the pipe lives in LiveSplit's
 * own system; under Proton only inside the same Wine prefix): native Linux logs once that it has no LiveSplit pipe.
 */
#include "livesplit.h"

#include <stdio.h>
#include <string.h>

#include "settings.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define QLEN  32
#define QLINE 48

static CRITICAL_SECTION s_lock;
static char s_q[QLEN][QLINE];
static int s_qhead, s_qn;
static HANDLE s_wake;
static volatile LONG s_started;
static double s_sent_at = -1.0;          /* the total last sent (ms), for the 10-a-second rate */

static void put(const char *line)
{
    EnterCriticalSection(&s_lock);
    if (s_qn < QLEN) {
        strncpy_s(s_q[(s_qhead + s_qn) % QLEN], QLINE, line, _TRUNCATE);
        s_qn++;
    }
    LeaveCriticalSection(&s_lock);
    SetEvent(s_wake);
}

static DWORD WINAPI sender(LPVOID unused)
{
    HANDLE pipe = INVALID_HANDLE_VALUE;
    ULONGLONG tried = 0;
    int told_missing = 0, told_on = 0;
    (void)unused;

    for (;;) {
        char line[QLINE + 2];
        WaitForSingleObject(s_wake, 200);
        for (;;) {
            DWORD wrote;
            int have;
            if (pipe == INVALID_HANDLE_VALUE) {
                const ULONGLONG now = GetTickCount64();
                if (tried && now - tried < 2000)
                    break;
                tried = now;
                pipe = CreateFileW(L"\\\\.\\pipe\\LiveSplit", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                                   0, NULL);
                if (pipe == INVALID_HANDLE_VALUE) {
                    if (!told_missing++)
                        fprintf(stderr, "[LIVESPLIT] LiveSplit is not running (no pipe, error %lu): trying again "
                                "every 2 s\n", (unsigned long)GetLastError());
                    EnterCriticalSection(&s_lock);
                    if (s_qn > QLEN / 2) {          /* keep only the newest half while nobody listens */
                        s_qhead = (s_qhead + s_qn - QLEN / 2) % QLEN;
                        s_qn = QLEN / 2;
                    }
                    LeaveCriticalSection(&s_lock);
                    break;
                }
                told_missing = 0;
                if (!told_on++)
                    fprintf(stderr, "[LIVESPLIT] connected to LiveSplit's pipe\n");
            }
            EnterCriticalSection(&s_lock);
            have = s_qn > 0;
            if (have) {
                snprintf(line, sizeof line, "%s\r\n", s_q[s_qhead]);
                s_qhead = (s_qhead + 1) % QLEN;
                s_qn--;
            }
            LeaveCriticalSection(&s_lock);
            if (!have)
                break;
            if (!WriteFile(pipe, line, (DWORD)strlen(line), &wrote, NULL)) {
                fprintf(stderr, "[LIVESPLIT] LiveSplit's pipe closed (error %lu)\n", (unsigned long)GetLastError());
                CloseHandle(pipe);
                pipe = INVALID_HANDLE_VALUE;
                told_on = 0;
                tried = GetTickCount64();
                break;
            }
        }
    }
    return 0;
}

int livesplit_on(void)
{
    const char *v = settings_live("livesplit");
    if (!v || *v != '1')
        return 0;
    if (!InterlockedExchange(&s_started, 1)) {
        HANDLE t;
        InitializeCriticalSection(&s_lock);
        s_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        t = CreateThread(NULL, 0, sender, NULL, 0, NULL);
        if (t)
            CloseHandle(t);
        fprintf(stderr, "[LIVESPLIT] on: the speedrun timer drives LiveSplit through \\\\.\\pipe\\LiveSplit\n");
    }
    return 1;
}

static void time_line(char *out, size_t n, double ms)
{
    unsigned long long t = ms > 0.0 ? (unsigned long long)ms : 0ull;
    snprintf(out, n, "setgametime %llu:%02llu:%02llu.%03llu", t / 3600000ull, t / 60000ull % 60ull,
             t / 1000ull % 60ull, t % 1000ull);
}

void livesplit_new_game(void)
{
    if (!livesplit_on())
        return;
    put("reset");
    put("starttimer");
    put("pausegametime");
    put("setgametime 0:00:00.000");
    s_sent_at = 0.0;
}

void livesplit_time(double total_ms)
{
    char line[QLINE];
    if (!livesplit_on() || (s_sent_at >= 0.0 && total_ms - s_sent_at < 100.0 && total_ms >= s_sent_at))
        return;
    time_line(line, sizeof line, total_ms);
    put(line);
    s_sent_at = total_ms;
}

void livesplit_split(double total_ms)
{
    char line[QLINE];
    if (!livesplit_on())
        return;
    time_line(line, sizeof line, total_ms);
    put(line);
    put("split");
    s_sent_at = total_ms;
    fprintf(stderr, "[LIVESPLIT] split at %.3f s\n", total_ms / 1000.0);
}

#else /* native Linux: no LiveSplit pipe */

int livesplit_on(void)
{
    static int told;
    const char *v = settings_live("livesplit");
    if (v && *v == '1' && !told++)
        fprintf(stderr, "[LIVESPLIT] not on this system (LiveSplit's pipe is Windows only)\n");
    return 0;
}

void livesplit_new_game(void)
{
    (void)livesplit_on();
}

void livesplit_time(double total_ms)
{
    (void)total_ms;
}

void livesplit_split(double total_ms)
{
    (void)total_ms;
}

#endif
