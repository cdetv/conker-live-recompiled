/* The Jukebox's player (to-do 518; juke_play.h). The user (2026-12-26) wants play / pause, previous, next, a seek bar and a
 * loop button; the game's music engine (XACT) can only start and stop a tune, and only where the level has its bank. So a
 * tune is read straight from the player's game folder, as raw sound, and played through a stream of our own.
 *
 * Where a tune is (scripts: every one of the Jukebox's 95 found this way, 2026-12-26):
 *   the game's tune table 0x00658FC8 (0x2C a tune): +0 its sound bank, +4 its cue, +8 a float, the variant's number;
 *   0x0065C018 + cue x 4: the cue's place in that bank; dvddata\Audio\conker_sb.bin: the sound banks one after the other
 *   ("SDBK"), a tune's bank n being the file's (n + 1)th from 0. A bank: +0x1A its cues (20 bytes each from 0x38: +2 the
 *   sound, 0xFFFF = by variant, +8 -> the variants: 4 bytes, then {u32 sound, u16 low, u16 high} with the number x 100),
 *   +0x1C its sounds (20 bytes each, right before the wave bank names), +0x22 / +8 the names (16 bytes each). A sound:
 *   +0xB bit 3 = one wave {u16 wave, u16 bank}, bit 4 = a list of them, else -> its events, the play event's wave.
 *   The wave bank (<name>.xwb): the wave's entry {.., format, offset, length, loop start, loop length}, 16-bit PCM, 2, 4
 *   or 6 channels (the Great Mighty Poo's song): the extra ones are mixed into the two.
 * Loop on: from the loop's end back to its start, as the game does; off: once to the end.
 *
 * The whole wave is read into memory by a thread (at most 37 MB); the stream's callback mixes from there. While a tune is on
 * the game's own music is silent (recomp_manual.c snd_offset_mb asks juke_play_hushes) but goes on unheard, so nothing of the
 * story's music is touched and it is simply back afterwards. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL3/SDL.h>

#include "recomp_types.h"
#include "juke_play.h"

extern const char *conker_GameDir(void);
#ifndef _WIN32
extern void xbox_SdlInitLock(void);
extern void xbox_SdlInitUnlock(void);
#else
#define xbox_SdlInitLock()   ((void)0)
#define xbox_SdlInitUnlock() ((void)0)
#endif

#define TUNES     0x00658FC8u
#define TUNE_SIZE 0x2Cu
#define TUNE_MOST 0x119
#define CUES      0x0065C018u

typedef struct {
    int16_t *pcm;                   /* two channels */
    uint32_t frames, loop_from, loop_to;
    int rate;
} Wave;

static SRWLOCK s_lock = SRWLOCK_INIT;   /* everything below; the callback takes it too */
static Wave s_wave;
static uint32_t s_at;                   /* the frame played next */
static int s_tune, s_reading, s_ended;
static unsigned s_gen;                  /* bumped by each start and stop: a slow read of an older one is thrown away */
static volatile LONG s_paused, s_loop;
static float s_gain, s_now;             /* asked, and where the glide is */
static SDL_AudioStream *s_out;
static FILE *s_raw;                     /* RECOMP_JUKEBOX_RAW=<file>: what is played, raw (tests) */

/* ---- finding a tune ---- */

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint8_t *file_all(const char *name, size_t *size)
{
    char path[MAX_PATH];
    FILE *f = NULL;
    uint8_t *d = NULL;
    long n;

    sprintf_s(path, sizeof path, "%s\\dvddata\\Audio\\%s", conker_GameDir() ? conker_GameDir() : ".", name);
    if (fopen_s(&f, path, "rb") || !f)
        return NULL;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n < 64 * 1024 * 1024 && !fseek(f, 0, SEEK_SET)
        && (d = (uint8_t *)malloc((size_t)n)) != NULL && fread(d, 1, (size_t)n, f) != (size_t)n) {
        free(d);
        d = NULL;
    }
    *size = d ? (size_t)n : 0;
    fclose(f);
    return d;
}

/* Sound bank `want` of the file: its bytes. */
static const uint8_t *bank_at(const uint8_t *d, size_t n, int want, size_t *len)
{
    size_t p = 0, q;
    int i = -1;
    for (; p + 4 <= n; p++) {
        if (memcmp(d + p, "SDBK", 4) || ++i < want)
            continue;
        for (q = p + 4; q + 4 <= n && memcmp(d + q, "SDBK", 4); q++)
            ;
        *len = q + 4 <= n ? q - p : n - p;
        return d + p;
    }
    return NULL;
}

/* The tune's wave: its bank's name and number. 0 = not found. */
static int find_wave(int tune, char bank[17], int *wave)
{
    const uint32_t e = TUNES + TUNE_SIZE * (uint32_t)tune, cue = MEM32(e + 4u);
    const int number = (int)lrintf(MEMF(e + 8u) * 100.0f);
    size_t n, len;
    uint8_t *file;
    const uint8_t *s, *r = NULL;
    uint32_t place, sound, names, sounds, v;
    int ok = 0;

    if (cue >= 0x10000u || !(file = file_all("conker_sb.bin", &n)))
        return 0;
    place = MEM32(CUES + 4u * cue);
    s = bank_at(file, n, (int)MEM32(e) + 1, &len);
    if (s && len > 0x38u && place < u16(s + 0x1Au) && 0x38u + 20u * place + 20u <= len) {
        const uint8_t *c = s + 0x38u + 20u * place;
        names = u32(s + 8u);
        sounds = names - 20u * u16(s + 0x1Cu);
        sound = u16(c + 2);
        if (sound == 0xFFFFu) {         /* by the variant's number */
            for (v = u32(c + 8) + 4u; v + 8u <= len; v += 8u) {
                if (u32(s + v) >= u16(s + 0x1Cu) || u16(s + v + 4) > u16(s + v + 6))
                    break;
                if (number >= u16(s + v + 4) && number <= u16(s + v + 6)) {
                    sound = u32(s + v);
                    break;
                }
            }
        }
        if (sound < u16(s + 0x1Cu) && sounds + 20u * sound + 20u <= len)
            r = s + sounds + 20u * sound;
    }
    if (r) {
        uint32_t at = 0;                /* -> {u16 wave, u16 bank} */
        v = u32(r);
        if (r[11] & 8)
            at = (uint32_t)(r - s);
        else if (r[11] & 0x10)
            at = v + 4u;
        else if (v + 4u <= len) {
            uint32_t q = u32(s + v) >> 8;
            for (int k = s[v]; k > 0 && !at && q + 12u <= len; k--) {
                if ((s[q] == 0 || s[q] == 1) && s[q + 4] >= 4)
                    at = s[q + 5] & 4 ? u32(s + q + 8) + 4u : q + 8u;
                q += 8u + s[q + 4];
            }
        }
        if (at && at + 4u <= len && u16(s + at + 2) < u16(s + 0x22u) && names + 16u * u16(s + at + 2) + 16u <= len) {
            memcpy(bank, s + names + 16u * u16(s + at + 2), 16);
            bank[16] = 0;
            *wave = u16(s + at);
            ok = 1;
        }
    }
    free(file);
    return ok;
}

/* The wave read and made two channels. */
static int read_wave(const char *bank, int wave, Wave *w)
{
    char path[MAX_PATH];
    uint8_t h[40], n[0x20], e[24];
    uint32_t esz, off, len, fmt, ch, frames, in;
    int16_t *raw = NULL;
    FILE *f = NULL;

    memset(w, 0, sizeof *w);
    sprintf_s(path, sizeof path, "%s\\dvddata\\Audio\\%s.xwb", conker_GameDir() ? conker_GameDir() : ".", bank);
    if (fopen_s(&f, path, "rb") || !f)
        return 0;
    if (fread(h, 1, sizeof h, f) != sizeof h || _fseeki64(f, u32(h + 8), SEEK_SET) || fread(n, 1, sizeof n, f) != sizeof n
        || (uint32_t)wave >= u32(n + 4) || (esz = u32(n + 0x18)) < sizeof e
        || _fseeki64(f, (int64_t)u32(h + 16) + (int64_t)wave * esz, SEEK_SET) || fread(e, 1, sizeof e, f) != sizeof e)
        goto bad;
    fmt = u32(e + 4);
    ch = fmt >> 2 & 7u;
    off = u32(h + 32) + u32(e + 8);
    len = u32(e + 12);
    if ((fmt & 3u) || !ch || ch > 6u || len < 4096u || len > 64u * 1024u * 1024u)
        goto bad;                       /* (every tune's is 16-bit PCM) */
    frames = len / (2u * ch);
    if (!(raw = (int16_t *)malloc(len)) || _fseeki64(f, off, SEEK_SET) || fread(raw, 1, len, f) != len)
        goto bad;
    if (ch != 2) {
        for (uint32_t i = 0; i < frames; i++) {
            const int16_t *s = raw + i * ch;
            float l = s[0], r = ch > 1 ? s[1] : s[0];
            if (ch == 6) {              /* front, front, centre, bass, back, back */
                l = 0.6f * (l + 0.7f * s[2] + 0.7f * s[4] + 0.5f * s[3]);
                r = 0.6f * (r + 0.7f * s[2] + 0.7f * s[5] + 0.5f * s[3]);
            } else if (ch == 4) {
                l = 0.7f * (l + s[2]);
                r = 0.7f * (r + s[3]);
            }
            raw[i * 2] = (int16_t)(l > 32767.0f ? 32767.0f : l < -32768.0f ? -32768.0f : l);
            raw[i * 2 + 1] = (int16_t)(r > 32767.0f ? 32767.0f : r < -32768.0f ? -32768.0f : r);
        }
    }
    w->pcm = raw;
    w->frames = frames;
    w->rate = (int)(fmt >> 5 & 0x3FFFFFFu);
    w->loop_from = 0;
    w->loop_to = frames;
    in = u32(e + 20) / (2u * ch);
    if (in > 1000u && u32(e + 16) / (2u * ch) + in <= frames) {
        w->loop_from = u32(e + 16) / (2u * ch);
        w->loop_to = w->loop_from + in;
    }
    fclose(f);
    return 1;
bad:
    free(raw);
    fclose(f);
    return 0;
}

/* ---- playing ---- */

static void SDLCALL out_cb(void *user, SDL_AudioStream *st, int additional, int total)
{
    int16_t buf[1024];
    (void)user;
    (void)total;
    AcquireSRWLockExclusive(&s_lock);
    while (additional > 0) {
        const int n = additional / 4 < 512 ? (additional + 3) / 4 : 512;
        for (int i = 0; i < n; i++) {
            const int on = s_wave.pcm && !s_paused && !s_ended;
            const float want = on ? s_gain : 0.0f;
            s_now += (want - s_now) * 0.002f;       /* no click at a pause or a change of volume */
            if (!s_wave.pcm || s_ended || (s_paused && s_now < 0.0005f)) {
                buf[2 * i] = buf[2 * i + 1] = 0;
                continue;
            }
            buf[2 * i] = (int16_t)(s_wave.pcm[2 * s_at] * s_now);
            buf[2 * i + 1] = (int16_t)(s_wave.pcm[2 * s_at + 1] * s_now);
            if (++s_at == s_wave.loop_to && s_loop)
                s_at = s_wave.loop_from;
            if (s_at >= s_wave.frames) {
                s_at = s_loop ? s_wave.loop_from : 0;
                s_ended = !s_loop;
            }
        }
        SDL_PutAudioStreamData(st, buf, n * 4);
        if (s_raw)
            fwrite(buf, 4, (size_t)n, s_raw);
        additional -= n * 4;
    }
    ReleaseSRWLockExclusive(&s_lock);
}

typedef struct { int tune; unsigned gen; } Job;

static DWORD WINAPI reader(void *arg)
{
    const Job j = *(Job *)arg;
    char bank[17] = "?";
    int wave = 0, ok;
    Wave w;
    int16_t *old = NULL;

    free(arg);
    memset(&w, 0, sizeof w);
    ok = find_wave(j.tune, bank, &wave) && read_wave(bank, wave, &w);
    AcquireSRWLockExclusive(&s_lock);
    if (j.gen != s_gen) {
        old = w.pcm;                    /* another was asked for meanwhile */
    } else {
        old = s_wave.pcm;
        s_wave = w;
        s_at = 0;
        s_now = 0.0f;
        s_reading = s_ended = 0;
        if (!ok)
            s_tune = 0;
        if (s_out && ok) {
            SDL_AudioSpec sp = { SDL_AUDIO_S16, 2, w.rate };
            SDL_SetAudioStreamFormat(s_out, &sp, NULL);
        }
    }
    ReleaseSRWLockExclusive(&s_lock);
    free(old);
    if (ok)
        fprintf(stderr, "[JUKEBOX] tune %d: %s wave %d, %.1f s, loop %.1f-%.1f s\n", j.tune, bank, wave,
                (double)w.frames / w.rate, (double)w.loop_from / w.rate, (double)w.loop_to / w.rate);
    else
        fprintf(stderr, "[JUKEBOX] tune %d could not be read (%s wave %d)\n", j.tune, bank, wave);
    return 0;
}

static int device(void)
{
    static int st;
    if (s_out)
        return 1;
    if (!st) {
        xbox_SdlInitLock();
        st = SDL_InitSubSystem(SDL_INIT_AUDIO) ? 1 : -1;
        xbox_SdlInitUnlock();
    }
    if (st > 0) {
        const char *raw = getenv("RECOMP_JUKEBOX_RAW");
        if (raw && *raw && !s_raw)
            s_raw = fopen(raw, "wb");
        const SDL_AudioSpec sp = { SDL_AUDIO_S16, 2, 44100 };
        s_out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, out_cb, NULL);
        if (s_out && SDL_ResumeAudioStreamDevice(s_out))
            return 1;
    }
    fprintf(stderr, "[JUKEBOX] no sound device: %s\n", SDL_GetError());
    return 0;
}

int juke_play_start(int tune)
{
    Job *j;
    HANDLE t;

    if (tune < 1 || tune >= TUNE_MOST || !g_xbox_mem_offset || !device() || !(j = (Job *)malloc(sizeof *j)))
        return 0;
    AcquireSRWLockExclusive(&s_lock);
    j->tune = s_tune = tune;
    j->gen = ++s_gen;
    s_reading = 1;
    s_ended = 0;
    ReleaseSRWLockExclusive(&s_lock);
    InterlockedExchange(&s_paused, 0);
    t = CreateThread(NULL, 0, reader, j, 0, NULL);
    if (!t) {
        free(j);
        juke_play_stop();
        return 0;
    }
    CloseHandle(t);
    return 1;
}

void juke_play_stop(void)
{
    int16_t *old;
    AcquireSRWLockExclusive(&s_lock);
    old = s_wave.pcm;
    memset(&s_wave, 0, sizeof s_wave);
    s_gen++;
    s_tune = s_reading = s_ended = 0;
    s_at = 0;
    ReleaseSRWLockExclusive(&s_lock);
    InterlockedExchange(&s_paused, 0);
    free(old);
}

int juke_play_tune(void)
{
    return s_tune;
}

void juke_play_pause(int on)
{
    InterlockedExchange(&s_paused, on != 0);
}

int juke_play_paused(void)
{
    return s_tune && s_paused;
}

void juke_play_loop(int on)
{
    InterlockedExchange(&s_loop, on != 0);
}

int juke_play_looped(void)
{
    return (int)s_loop;
}

void juke_play_seek(float seconds)
{
    AcquireSRWLockExclusive(&s_lock);
    if (s_wave.pcm && !s_reading) {
        const double f = (double)(seconds < 0.0f ? 0.0f : seconds) * s_wave.rate;
        s_at = f >= (double)s_wave.frames - 1.0 ? s_wave.frames - 1u : (uint32_t)f;
        s_ended = 0;
        s_now = 0.0f;
    }
    ReleaseSRWLockExclusive(&s_lock);
}

int juke_play_at(float *seconds, float *length)
{
    int ok;
    AcquireSRWLockShared(&s_lock);
    ok = s_tune && s_wave.pcm && !s_reading;
    *seconds = ok ? (float)((double)s_at / s_wave.rate) : 0.0f;
    *length = ok ? (float)((double)s_wave.frames / s_wave.rate) : 0.0f;
    ReleaseSRWLockShared(&s_lock);
    return ok;
}

int juke_play_ended(void)
{
    int e;
    AcquireSRWLockExclusive(&s_lock);
    e = s_ended && s_tune;
    ReleaseSRWLockExclusive(&s_lock);
    return e;
}

int juke_play_hushes(void)
{
    return s_tune != 0 && !s_paused;
}

void juke_play_frame(float gain)
{
    static ULONGLONG idle;
    s_gain = gain;
    if (s_tune || !s_out) {
        idle = 0;
    } else if (!idle) {
        idle = GetTickCount64();
    } else if (GetTickCount64() - idle > 3000u) {   /* nothing on: the device is let go */
        SDL_DestroyAudioStream(s_out);
        s_out = NULL;
        idle = 0;
    }
}
