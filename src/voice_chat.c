/* voice_chat.c: voice chat in online play (to-do 429; docs/research/mp/voice-chat.md).
 *
 * The user's design (2026-12-14 and 15): T talks to your team, Y to everyone ("world"), push to talk or toggle (a
 * setting); the lobby is always world; on the controller the radio button (White, RB) held = team, double tap and
 * hold = world (the user 2026-12-17: "Swap them": the other way round until then); in Free for All and Gun Game both are proximity chat; a small letter on the HUD while the microphone is
 * active; the PC's microphones through SDL3 with a list, a microphone and a voice volume; split screen: player one only.
 *
 * How it works: the original's own voice chat carries it. Its voice engine (XHV, in the game's code) wants an Xbox
 * Communicator, which never was there for us: we stand in for XAPI's microphone and headphone objects, so XHV encodes
 * our microphone's 20 ms packets with its own codec, and Conker sends them as it did (VoiceD messages, its radio slots
 * and team / everyone channels). What had kept it silent (code digs 2026-12-14 / 15): System Link talkers get an
 * "inactive" mode (voice_mode_pick), and the codec refuses to start unless the processor says "family 6 with SSE"
 * (0x00449E60, a cpuid our translation leaves out). What arrives: Conker drops a VoiceD message's sound outside Xbox
 * Live (it wants a Live login), so we hand it to XHV ourselves (voice_received), take each talker's decoded 20 ms
 * (voice_decoded: 8 kHz mono, after XHV's own jitter buffer) and play them in a stream of our own, each with the volume
 * of his distance in the modes without teams: the original's way out, the Communicator's headphone through the APU's
 * DSP, is silent here.
 *
 * Who talks and the mutes (voice_people): the other machines' first players by name, once a frame; a mute is ours alone
 * (that voice is left out of our mix, nobody is told) and kept by the name until the game is closed, so a player who
 * leaves and comes back stays muted.
 *
 * The key is a gate on the microphone: closed = silence, and XHV sends nothing. The recording waits in a ring with a
 * read cursor: the controller's press is only known to be a hold or the first tap after TAP_MS, and the ring then
 * starts at the press, so no word is cut off (it arrives that much later).
 *
 * RECOMP_VOICE=1 / 0 over the setting. Tests: RECOMP_VOICE_MIC_WAV=<16 kHz mono 16-bit WAV, looped> or =tone instead of
 * a microphone; RECOMP_VOICE_OUT_RAW=<file>: what is played, raw 8 kHz mono 16-bit; RECOMP_VOICE_LOG=1: [VOICE] 5 s
 * lines; the console's `voice`. Never logs or stores what is said otherwise. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "recomp_types.h"
#include "voice_chat.h"
#include "controls.h"
#include "game_modes.h"
#include "name_filter.h"
#include "photo_mode.h"                 /* overlay_menu_open */
#include "settings.h"

#define GAME_TYPE    0x00863D04u        /* 2 System Link */
#define SESSION      0x00863D08u        /* 2 lobby, 3 match */
#define LEVEL_NOW    0x007FA1F8u
#define CHARS        0x0084A5F8u
#define LOCAL_IDX    0x00862CCBu        /* s8 x2 */
#define LOCAL_TEAM   0x00862CC0u
#define MACHINES     0x00864EC8u        /* 0xA50 each */
#define MACHINE_COUNT 0x00864EC1u
#define PAD_RECS     0x008470FCu        /* -> a player's pad; +8 -> its record, +4 the held buttons */
#define PAD_WHITE    0x2000u
#define TALKING      0x0077A606u        /* u8, 0x3210 a player: his voice was encoded in the last 0.5 s */
#define RADIO        0x0086EC78u        /* 8 rows of 12: s16 channel, s16 owner, +8 the owner's player */
#define OWN_UID      0x0086E9A0u        /* s16: this machine's number (-2: the host, -1 in the rows) */
#define ENGINE       0x00849E74u        /* -> Conker's voice object; +0x14 the XHV engine */
#define XHV          0x0075F11Cu

#define MIC_TYPE     0x00558344u        /* XAPI's device tables: the Communicator's microphone, its headphone */
#define HEAD_TYPE    0x00558350u
#define MEDIA_VTABLE 0x00561BFCu

#define MIC_HZ       16000
#define MIC_PACKET   320                /* 20 ms */
#define OUT_HZ       8000
#define OUT_PACKET   160
#define TAP_MS       250u               /* a press this long is a hold (the first tap of two is shorter) */
#define GAP_MS       320u               /* the second press comes within this */
#define NEAR_FULL    500.0f             /* the proximity chat: full volume to here, none from NEAR_NONE on */
#define NEAR_NONE    3500.0f

extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */
extern void sub_0043677C(void);         /* XHV's microphone completion (stdcall stream ctx, packet ctx, status) */
extern void sub_00436793(void);         /* XHV's headphone completion (the same) */
extern void sub_0043441B(void);         /* XHV: a packet of a remote talker (stdcall engine, id lo, hi, port, data, n) */
#ifndef _WIN32                          /* native Linux: SDL is the window, input and sound too, started one at a time */
extern void xbox_SdlInitLock(void);
extern void xbox_SdlInitUnlock(void);
#else
#define xbox_SdlInitLock()   ((void)0)
#define xbox_SdlInitUnlock() ((void)0)
#endif

enum { GATE_OFF, GATE_TEAM, GATE_WORLD };

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static int env_int(const char *name, int dflt)
{
    const char *v = getenv(name);
    return v && *v ? atoi(v) : dflt;
}

int voice_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *v = getenv("RECOMP_VOICE");
        if (v && *v)
            on = *v != '0';
        else {
            v = settings_get("voice_chat");
            on = v && *v == '1';
        }
        fprintf(stderr, "[VOICE] voice chat %s\n", on ? "on" : "off");
    }
    return on;
}

static int s_log;

/* ==== the microphone: a ring of 16 kHz samples, written by the recording device (or a test sound), read by the pump ==== */

#define CAP_LEN (MIC_HZ * 4)
static SRWLOCK s_lock = SRWLOCK_INIT;   /* the rings, the gate, the stand-ins */
static int16_t s_cap[CAP_LEN];
static uint64_t s_cap_w;                /* samples written so far */
static uint64_t s_rd, s_rd_end;         /* the pump reads [s_rd, s_rd_end) */
static volatile LONG s_gate;            /* GATE_*: the channel the open microphone talks on */
static volatile LONG s_chan = GATE_WORLD;   /* ... the last one (what is still in the ring goes there) */
static SDL_AudioStream *s_mic;
static int s_mic_tried;
static char s_mic_name[128];
static int s_mic_peak;                  /* since the last frame: 0..32767 */
static float s_mic_gain = 1.0f, s_out_gain = 1.0f;

static void cap_put(const int16_t *p, int n)
{
    int i;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < n; i++) {
        const int v = abs(p[i]);
        s_cap[s_cap_w++ % CAP_LEN] = p[i];
        if (v > s_mic_peak)
            s_mic_peak = v;
    }
    ReleaseSRWLockExclusive(&s_lock);
}

static void SDLCALL mic_cb(void *user, SDL_AudioStream *st, int additional, int total)
{
    int16_t buf[1024];
    int n;
    (void)user;
    (void)additional;
    (void)total;
    while ((n = SDL_GetAudioStreamData(st, buf, sizeof buf)) > 0)
        cap_put(buf, n / 2);
}

/* A test sound in the microphone's place: the WAV's samples, or a 140 Hz buzz in 300 ms syllables. 0 = none. */
static int test_sound(int16_t *out, int n)
{
    static int kind = -1;
    static int16_t *wav;
    static size_t wav_n, at;
    static uint32_t t;
    int i;
    if (kind < 0) {
        const char *p = getenv("RECOMP_VOICE_MIC_WAV");
        FILE *f;
        kind = 0;
        if (p && !strcmp(p, "tone"))
            kind = 1;
        else if (p && *p && (f = fopen(p, "rb")) != NULL) {
            uint8_t h[12], ck[8];
            if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4))
                while (fread(ck, 1, 8, f) == 8) {
                    const uint32_t len = (uint32_t)ck[4] | (uint32_t)ck[5] << 8 | (uint32_t)ck[6] << 16
                                         | (uint32_t)ck[7] << 24;
                    if (!memcmp(ck, "data", 4)) {
                        if (len < 64u << 20 && (wav = (int16_t *)malloc(len + 2u)) != NULL)
                            wav_n = fread(wav, 1, len, f) / 2u;
                        break;
                    }
                    fseek(f, (long)((len + 1u) & ~1u), SEEK_CUR);
                }
            fclose(f);
            kind = wav_n ? 2 : 0;
        }
        if (kind)
            fprintf(stderr, "[VOICE] microphone: %s\n", kind == 1 ? "a test tone" : "a test WAV");
    }
    for (i = 0; kind && i < n; i++, t++) {
        if (kind == 2) {
            out[i] = wav[at];
            at = (at + 1u) % wav_n;
        } else {
            const uint32_t ph = t % 7200u;
            const double env = ph < 4800u ? sin(3.14159265 * (double)ph / 4800.0) : 0.0;
            double v = 0.0;
            int k;
            for (k = 1; k <= 12; k++)
                v += sin(2.0 * 3.14159265 * 140.0 * (double)k * (double)t / MIC_HZ) / (double)k;
            out[i] = (int16_t)(v * env * 5000.0);
        }
    }
    return kind != 0;
}

/* ==== what arrives: each talker's decoded 20 ms in a ring, mixed by our playback stream ==== */

#define TALKERS  16
#define RING     (OUT_HZ)               /* 1 s */
#define PREBUF   (OUT_PACKET * 3)       /* 60 ms before a talker starts sounding */
typedef struct {
    int id;                             /* XHV's: the player's slot + 10; 0 free */
    int16_t pcm[RING];
    uint32_t w, r;
    int playing;
    float gain, want;                   /* the volume by distance, moved a step a packet */
    int slot, chan;                     /* his character here (-1 none yet); the channel he last spoke on */
    int muted;                          /* by this player */
    DWORD heard;
} Talker;
static Talker s_talk[TALKERS];
static SDL_AudioStream *s_out;
static FILE *s_raw;
static unsigned s_n_mic, s_n_head, s_n_enc, s_n_rx, s_n_dec, s_n_out;

/* The other players who could talk, by name, and the names muted (s_lock). */
#define PEOPLE    15
#define MUTES     32
#define TALK_MS   500u                  /* heard this lately = talking (a breath does not blink the name) */
typedef struct { char raw[VOICE_NAME], shown[VOICE_NAME]; int id; } Person;
static Person s_people[PEOPLE];
static int s_npeople;
static char s_mutes[MUTES][VOICE_NAME];
static int s_nmutes;

static int mute_at(const char *raw)     /* its place in s_mutes, -1 none */
{
    int i;
    for (i = 0; i < s_nmutes; i++)
        if (!strcmp(s_mutes[i], raw))
            return i;
    return -1;
}

static Talker *talker_of(int id, int make)
{
    int i, old = 0;
    for (i = 0; i < TALKERS; i++)
        if (s_talk[i].id == id)
            return &s_talk[i];
    if (!make)
        return NULL;
    for (i = 0; i < TALKERS; i++)
        if (!s_talk[i].id || s_talk[i].heard < s_talk[old].heard) {
            old = i;
            if (!s_talk[i].id)
                break;
        }
    memset(&s_talk[old], 0, sizeof s_talk[old]);
    s_talk[old].id = id;
    s_talk[old].slot = -1;
    s_talk[old].gain = s_talk[old].want = 1.0f;
    return &s_talk[old];
}

/* The next `n` samples for the speakers (the device's thread). */
static void mix(int16_t *out, int n)
{
    int i, k, loud = 0;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < n; i++) {
        float v = 0.0f;
        for (k = 0; k < TALKERS; k++) {
            Talker *t = &s_talk[k];
            const uint32_t have = t->w - t->r;
            if (!t->id)
                continue;
            if (!t->playing && (have >= PREBUF || (have && GetTickCount() - t->heard > 80u))) {
                t->playing = 1;
                t->gain = t->muted ? 0.0f : t->want;    /* from his first word on, not a slide from the last one */
            }
            if (!t->playing)
                continue;
            if (!have) {
                t->playing = 0;         /* ran dry: the next words wait for a little store again */
                continue;
            }
            t->gain += ((t->muted ? 0.0f : t->want) - t->gain) * 0.004f;
            v += (float)t->pcm[t->r++ % RING] * t->gain;
        }
        v *= s_out_gain;
        v = v > 32000.0f ? 32000.0f : v < -32000.0f ? -32000.0f : v;
        out[i] = (int16_t)v;
        loud |= abs(out[i]) > 200;
    }
    ReleaseSRWLockExclusive(&s_lock);
    s_n_out += (unsigned)loud;
    if (s_raw && loud) {
        fwrite(out, 2, (size_t)n, s_raw);
        fflush(s_raw);
    }
}

static void SDLCALL out_cb(void *user, SDL_AudioStream *st, int additional, int total)
{
    int16_t buf[OUT_PACKET];
    (void)user;
    (void)total;
    while (additional > 0) {
        const int n = additional / 2 < OUT_PACKET ? (additional + 1) / 2 : OUT_PACKET;
        mix(buf, n);
        SDL_PutAudioStreamData(st, buf, n * 2);
        additional -= n * 2;
    }
}

/* ==== the devices: open in an online lobby or match only, so a microphone is never in use elsewhere ==== */

static int audio_ready(void)
{
    static int st;
    if (!st) {
        xbox_SdlInitLock();
        st = SDL_InitSubSystem(SDL_INIT_AUDIO) ? 1 : -1;
        xbox_SdlInitUnlock();
        if (st < 0)
            fprintf(stderr, "[VOICE] SDL audio did not start: %s\n", SDL_GetError());
    }
    return st > 0;
}

static void mic_open(void)
{
    SDL_AudioSpec sp;
    SDL_AudioDeviceID dev = SDL_AUDIO_DEVICE_DEFAULT_RECORDING;
    SDL_AudioDeviceID *ids;
    const char *want = settings_get("voice_device"), *nm;
    int i, n = 0;
    strcpy_s(s_mic_name, sizeof s_mic_name, want ? want : "");
    if (want && *want && (ids = SDL_GetAudioRecordingDevices(&n)) != NULL) {
        for (i = 0; i < n; i++)
            if ((nm = SDL_GetAudioDeviceName(ids[i])) != NULL && !strcmp(nm, want))
                dev = ids[i];
        SDL_free(ids);
        if (dev == SDL_AUDIO_DEVICE_DEFAULT_RECORDING)
            fprintf(stderr, "[VOICE] the chosen microphone is not plugged in: the system's default one\n");
    }
    memset(&sp, 0, sizeof sp);
    sp.format = SDL_AUDIO_S16;
    sp.channels = 1;
    sp.freq = MIC_HZ;
    s_mic = SDL_OpenAudioDeviceStream(dev, &sp, mic_cb, NULL);
    if (s_mic && SDL_ResumeAudioStreamDevice(s_mic))
        fprintf(stderr, "[VOICE] microphone open\n");
    else
        fprintf(stderr, "[VOICE] no microphone: %s\n", SDL_GetError());
    fflush(stderr);
}

static void devices(int want)
{
    const char *name = settings_get("voice_device");
    if (want && !s_out && audio_ready()) {
        const char *p = getenv("RECOMP_VOICE_OUT_RAW");
        SDL_AudioSpec sp;
        memset(&sp, 0, sizeof sp);
        sp.format = SDL_AUDIO_S16;
        sp.channels = 1;
        sp.freq = OUT_HZ;
        if (p && *p && !s_raw)
            s_raw = fopen(p, "wb");
        s_out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, out_cb, NULL);
        if (!s_out || !SDL_ResumeAudioStreamDevice(s_out))
            fprintf(stderr, "[VOICE] the voices cannot be played: %s\n", SDL_GetError());
    }
    if (want && s_mic_tried && strcmp(name ? name : "", s_mic_name)) {      /* another one picked in F2 */
        if (s_mic)
            SDL_DestroyAudioStream(s_mic);
        s_mic = NULL;
        s_mic_tried = 0;
    }
    if (want && !s_mic_tried && audio_ready()) {
        int16_t probe;
        s_mic_tried = 1;
        if (!test_sound(&probe, 1))
            mic_open();
    }
    if (!want && (s_mic || s_out || s_mic_tried)) {
        if (s_mic)
            SDL_DestroyAudioStream(s_mic);
        if (s_out)
            SDL_DestroyAudioStream(s_out);
        s_mic = s_out = NULL;
        s_mic_tried = 0;
        fprintf(stderr, "[VOICE] microphone closed\n");
        fflush(stderr);
    }
}

int voice_devices(const char **names, int max)
{
    static char kept[16][128];
    static int n;
    static DWORD at;
    int i, count = 0;
    if (!at || GetTickCount() - at > 2000u) {
        SDL_AudioDeviceID *ids = audio_ready() ? SDL_GetAudioRecordingDevices(&count) : NULL;
        at = GetTickCount() ? GetTickCount() : 1u;
        for (i = n = 0; ids && i < count && n < 16; i++) {
            const char *nm = SDL_GetAudioDeviceName(ids[i]);
            if (nm && *nm)
                strncpy_s(kept[n++], sizeof kept[0], nm, _TRUNCATE);
        }
        SDL_free(ids);
    }
    for (i = 0; i < n && i < max; i++)
        names[i] = kept[i];
    return i;
}

/* ==== the gate: the keys and the pad ==== */

static void gate_open(int chan, DWORD ms_ago)
{
    AcquireSRWLockExclusive(&s_lock);
    if (InterlockedExchange(&s_gate, chan) == GATE_OFF) {
        const uint64_t back = (uint64_t)ms_ago * MIC_HZ / 1000u;
        s_rd = s_cap_w > back ? s_cap_w - back : 0;
        s_rd_end = UINT64_MAX;
    }
    InterlockedExchange(&s_chan, chan);
    ReleaseSRWLockExclusive(&s_lock);
}

static void gate_close(void)
{
    AcquireSRWLockExclusive(&s_lock);
    if (InterlockedExchange(&s_gate, GATE_OFF) != GATE_OFF)
        s_rd_end = s_cap_w;             /* what was said until now still goes out */
    ReleaseSRWLockExclusive(&s_lock);
}

static int front_end_level(void)        /* the game's own list: "everyone" is the only channel there */
{
    const uint32_t l = MEM32(LEVEL_NOW);
    return l == 0x1Du || l == 0x46u || l == 0x47u;
}

static void gate_frame(void)
{
    static int key_was[2], by_key, pad_was, pad_st;     /* pad_st: 0 idle, 1 the first press, 2 the gap, 3 talking */
    static DWORD pad_at;
    const DWORD now = GetTickCount();
    const char *v = settings_get("voice_talk_mode");
    const int toggle = v && !strcmp(v, "toggle"), quiet = overlay_menu_open() != 0;
    const uint32_t pad = MEM32(PAD_RECS), rec = va_ok(pad) ? MEM32(pad + 8u) : 0u;
    const int held = !quiet && va_ok(rec) && (MEM32(rec + 4u) & PAD_WHITE) != 0;
    int k, key[2];
    key[0] = !quiet && controls_keys_held(CONTROLS_MP, controls_mp_keys(CONTROLS_MPK_VOICE_TEAM));
    key[1] = !quiet && controls_keys_held(CONTROLS_MP, controls_mp_keys(CONTROLS_MPK_VOICE_WORLD));
    for (k = 0; k < 2; k++) {
        const int chan = k ? GATE_WORLD : GATE_TEAM;
        if (key[k] && !key_was[k]) {
            if (toggle && by_key && s_gate == chan) {
                gate_close();
                by_key = 0;
            } else {
                gate_open(chan, 0);     /* the last one pressed wins */
                by_key = 1;
            }
        } else if (!toggle && !key[k] && key_was[k] && by_key && s_gate == chan) {
            if (key[!k])
                gate_open(k ? GATE_TEAM : GATE_WORLD, 0);
            else {
                gate_close();
                by_key = 0;
            }
        }
        key_was[k] = key[k];
    }
    if (held && !pad_was) {
        if (pad_st == 2 && now - pad_at <= GAP_MS) {
            gate_open(GATE_WORLD, 0);   /* tapped, then held: everyone */
            by_key = 0;
            pad_st = 3;
        } else
            pad_st = 1;
        pad_at = now;
    } else if (!held && pad_was) {
        if (pad_st == 3)
            gate_close();
        pad_st = pad_st == 1 ? 2 : 0;
        pad_at = now;
    } else if (held && pad_st == 1 && now - pad_at >= TAP_MS) {
        gate_open(GATE_TEAM, now - pad_at);     /* a hold: the team, from its first moment on */
        by_key = 0;
        pad_st = 3;
    } else if (!held && pad_st == 2 && now - pad_at > GAP_MS)
        pad_st = 0;
    pad_was = held;
}

/* The radio has given us a place on a channel. */
static int own_place(void)
{
    const int16_t own = (int16_t)MEM16(OWN_UID);
    int i;
    for (i = 0; i < 8; i++) {
        const uint32_t r = RADIO + 12u * (uint32_t)i;
        if ((int16_t)MEM16(r + 2u) == (own == -2 ? -1 : own) && !MEM8(r + 8u))
            return 1;
    }
    return 0;
}

/* Our voice goes out now: encoded a moment ago, and the radio gave us a place on its channel. */
static int sending(void)
{
    return MEM8(TALKING) && own_place();
}

/* The packets out, once a frame (0x0028B8F0): the game sends what is queued when it has a place on the radio and else
 * throws it away, and a place is given back after half a second of silence. So the start of every phrase was lost while
 * the host was asked: a frame or three, and the ping (30 fps: 12 to 15 % of the packets, 60 fps: 4 %; 2026-12-16). Now
 * they wait for the place, KEEP_PACKETS at most (a full channel: nobody hears it much later), never past a change of
 * channel (a word meant for the team never goes to everyone). begin returns the packets to keep, -1 none. */
#define QUEUE_COUNT  0x0077A60Cu        /* s16, 0x3210 a player */
#define KEEP_PACKETS 40                 /* 0.8 s */

int voice_send_begin(uint32_t player)
{
    static LONG chan_was = -1;
    const int n = player == 0u ? (int16_t)MEM16(QUEUE_COUNT) : 0;
    if (!voice_on() || player != 0u)
        return -1;
    if (s_chan != chan_was) {
        chan_was = s_chan;
        if (!own_place())
            return -1;
    }
    return n > 0 && n <= KEEP_PACKETS && MEM8(TALKING) && !own_place() ? n : -1;
}

void voice_send_end(uint32_t player, int keep)
{
    if (keep > 0 && player == 0u && !MEM16(QUEUE_COUNT) && MEM8(TALKING))
        MEM16(QUEUE_COUNT) = (uint16_t)keep;
}

/* The other machines' first players (only they talk), once a frame. */
static void people_frame(int online)
{
    Person now[PEOPLE];
    const int n = online ? (int8_t)MEM8(MACHINE_COUNT) : 0;
    int k, i, count = 0;
    for (k = 0; k < n && k < 15 && count < PEOPLE; k++) {
        const uint32_t e = MACHINES + 0xA50u * (uint32_t)k;
        Person *p = &now[count];
        if (MEM32(e + 0x754u) == 4u || !MEM8(e + 0x7BCu))
            continue;                   /* gone, or no name yet */
        for (i = 0; i < 16 && MEM8(e + 0x794u + (uint32_t)i); i++)
            p->raw[i] = (char)MEM8(e + 0x794u + (uint32_t)i);
        p->raw[i] = 0;
        if (!i)
            continue;
        memcpy(p->shown, p->raw, sizeof p->shown);
        if (name_filter_on())
            name_filter_censor(p->raw, p->shown, sizeof p->shown);
        p->id = (int8_t)MEM8(e + 0x14u) + 10;
        count++;
    }
    AcquireSRWLockExclusive(&s_lock);
    memcpy(s_people, now, sizeof s_people[0] * (size_t)count);
    s_npeople = count;
    for (i = 0; i < TALKERS; i++) {
        s_talk[i].muted = 0;
        for (k = 0; k < count; k++)
            if (s_talk[i].id && s_talk[i].id == s_people[k].id && mute_at(s_people[k].raw) >= 0)
                s_talk[i].muted = 1;
    }
    ReleaseSRWLockExclusive(&s_lock);
}

int voice_people(VoicePerson *out, int max)
{
    int i, k, n = 0;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < s_npeople && n < max; i++, n++) {
        const char *c = s_people[i].shown;
        char *o = out[n].name;
        for (; *c; c++) {               /* the game's letters are Latin-1 */
            const unsigned char b = (unsigned char)*c;
            if (b >= 0x80u) {
                *o++ = (char)(0xC0u | b >> 6);
                *o++ = (char)(0x80u | (b & 0x3Fu));
            } else
                *o++ = b < 0x20u ? ' ' : (char)b;
        }
        *o = 0;
        out[n].id = s_people[i].id;
        out[n].muted = mute_at(s_people[i].raw) >= 0;
        out[n].talking = 0;
        for (k = 0; k < TALKERS; k++)   /* near enough to be heard, too, in the modes without teams */
            if (s_talk[k].id == s_people[i].id && s_talk[k].w != 0u && GetTickCount() - s_talk[k].heard < TALK_MS
                && s_talk[k].want > 0.04f)
                out[n].talking = 1;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return n;
}

int voice_mute(int id, int on)
{
    int i, at, done = 0;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < s_npeople && !done; i++) {
        if (s_people[i].id != id)
            continue;
        done = 1;
        at = mute_at(s_people[i].raw);
        if (on && at < 0) {
            if (s_nmutes == MUTES) {    /* full: the oldest goes */
                memmove(s_mutes[0], s_mutes[1], sizeof s_mutes[0] * (MUTES - 1));
                s_nmutes--;
            }
            memcpy(s_mutes[s_nmutes++], s_people[i].raw, sizeof s_mutes[0]);
        } else if (!on && at >= 0) {
            memmove(s_mutes[at], s_mutes[at + 1], sizeof s_mutes[0] * (size_t)(s_nmutes - at - 1));
            s_nmutes--;
        }
    }
    ReleaseSRWLockExclusive(&s_lock);
    if (done)
        fprintf(stderr, "[VOICE] talker %d %s\n", id, on ? "muted" : "heard again");
    return done;
}

/* To-do 428: is the player with this name muted (his text goes with his voice; the user 2026-12-25)? */
int voice_name_muted(const char *raw)
{
    int r;
    AcquireSRWLockExclusive(&s_lock);
    r = raw && *raw && mute_at(raw) >= 0;
    ReleaseSRWLockExclusive(&s_lock);
    return r;
}

static volatile LONG s_board_at;        /* mp_board_draw's last time */

void voice_board_drawn(void)
{
    InterlockedExchange(&s_board_at, (LONG)(GetTickCount() ? GetTickCount() : 1u));
}

int voice_board_up(void)
{
    const LONG at = s_board_at;
    return at && GetTickCount() - (DWORD)at < 120u;
}

static volatile LONG s_mark;            /* the HUD's: the letter | 0x100 while we are heard */

int voice_mark(int *heard)
{
    const LONG m = s_mark;
    if (heard)
        *heard = (m & 0x100) != 0;
    return (int)(m & 0xFF);
}

void voice_frame(void)
{
    static DWORD said_at;
    int i, online;
    LONG mark = 0;
    online = MEM32(GAME_TYPE) == 2u && (MEM32(SESSION) == 2u || MEM32(SESSION) == 3u);
    if (!voice_on()) {
        people_frame(online);           /* to-do 428: the players and the mutes are text chat's too */
        return;
    }
    s_log = env_int("RECOMP_VOICE_LOG", 0);
    devices(online);
    people_frame(online);
    if (!online) {
        gate_close();
        InterlockedExchange(&s_mark, 0);
        return;
    }
    {
        const char *g = settings_get("voice_mic_volume"), *o = settings_get("voice_volume");
        s_mic_gain = g && *g ? (float)atof(g) / 100.0f : 1.0f;
        s_out_gain = o && *o ? (float)atof(o) / 100.0f : 1.0f;
    }
    gate_frame();
    if (s_gate != GATE_OFF) {
        mark = front_end_level() ? 'W' : gm_no_teams() ? 'P' : s_gate == GATE_TEAM ? 'T' : 'W';
        if (sending())
            mark |= 0x100;
    }
    InterlockedExchange(&s_mark, mark);
    /* The talkers' volumes: by distance in the modes without teams, full elsewhere. */
    {
        const uint32_t chars = MEM32(CHARS);
        const int me = (int8_t)MEM8(LOCAL_IDX);
        const int prox = gm_no_teams() && !front_end_level() && va_ok(chars) && me >= 0 && me < 16;
        AcquireSRWLockExclusive(&s_lock);
        for (i = 0; i < TALKERS; i++) {
            Talker *t = &s_talk[i];
            float want = 1.0f;
            if (!t->id)
                continue;
            if (prox && t->slot >= 0 && t->slot < 16) {
                const uint32_t a = chars + 0x6D0u * (uint32_t)me, b = chars + 0x6D0u * (uint32_t)t->slot;
                const float dx = MEMF(a + 0x78u) - MEMF(b + 0x78u), dy = MEMF(a + 0x7Cu) - MEMF(b + 0x7Cu);
                const float dz = MEMF(a + 0x80u) - MEMF(b + 0x80u);
                const float d = sqrtf(dx * dx + dy * dy + dz * dz);
                want = d <= NEAR_FULL ? 1.0f : d >= NEAR_NONE ? 0.0f : (NEAR_NONE - d) / (NEAR_NONE - NEAR_FULL);
                want *= want;
            }
            t->want = want;
        }
        ReleaseSRWLockExclusive(&s_lock);
    }
    if (s_log && GetTickCount() - said_at > 5000u) {
        const uint32_t e = MEM32(XHV);
        char who[160] = "";
        size_t len = 0;
        said_at = GetTickCount();
        for (i = 0; i < TALKERS && len < sizeof who - 48; i++)
            if (s_talk[i].id && GetTickCount() - s_talk[i].heard < 5000u)
                len += (size_t)snprintf(who + len, sizeof who - len, " %d(slot %d, ch %d, vol %.2f%s)", s_talk[i].id,
                                        s_talk[i].slot, s_talk[i].chan, s_talk[i].want,
                                        s_talk[i].muted ? ", muted" : "");
        fprintf(stderr, "[VOICE] 5 s: gate %ld, packets: microphone %u, encoded %u, received %u, decoded %u, headphone %u, "
                "played loud %u; XHV mode object %08X; talkers%s\n", s_gate, s_n_mic, s_n_enc, s_n_rx, s_n_dec, s_n_head,
                s_n_out, va_ok(e) ? MEM32(e + 0x48u) : 0u, len ? who : " none");
        fflush(stderr);
    }
}

/* ==== XAPI's Communicator, stood in for ==== */

typedef struct { uint32_t r[8]; } GRegs;

static void g_save(GRegs *g)
{
    g->r[0] = g_eax; g->r[1] = g_ecx; g->r[2] = g_edx; g->r[3] = g_ebx;
    g->r[4] = g_esi; g->r[5] = g_edi; g->r[6] = g_ebp; g->r[7] = g_esp;
}

static void g_restore(const GRegs *g)
{
    g_eax = g->r[0]; g_ecx = g->r[1]; g_edx = g->r[2]; g_ebx = g->r[3];
    g_esi = g->r[4]; g_edi = g->r[5]; g_ebp = g->r[6]; g_esp = g->r[7];
}

static void g_push(uint32_t v)
{
    g_esp -= 4;
    MEM32(g_esp) = v;
}

int voice_mode_pick(uint32_t ret)
{
    /* "Signed in to Xbox Live?" asked by the mode pickers 0x0027B080 / 0x0027B870: yes = voice chat, no = inactive */
    return voice_on() && ((ret >= 0x0027B080u && ret < 0x0027B213u) || (ret >= 0x0027B870u && ret < 0x0027B8CCu));
}

void voice_peek(uint32_t type)
{
    if (voice_on() && (type == MIC_TYPE || type == HEAD_TYPE))
        MEM32(type) |= 1u;              /* port 0 has one */
}

enum { VO_FREE, VO_MIC, VO_HEAD };
typedef struct {
    uint32_t va;                        /* the object (guest) */
    int kind, refs;
    uint32_t cb, ctx;                   /* the completion callback and its stream context */
    uint32_t q[4][6];                   /* XMEDIAPACKETs waiting (pvBuffer, size, pCompleted, pStatus, context, time) */
    int nq;
} Media;
static Media s_media[4];

static Media *media_of(uint32_t va)
{
    int i;
    for (i = 0; i < 4; i++)
        if (s_media[i].kind != VO_FREE && s_media[i].va == va)
            return &s_media[i];
    return NULL;
}

int voice_create(const uint32_t a[7])
{
    uint32_t obj;
    GRegs r;
    Media *m = NULL;
    int k;
    if (!voice_on() || (a[0] != MIC_TYPE && a[0] != HEAD_TYPE) || !va_ok(a[6]))
        return 0;
    g_save(&r);
    g_push(0x40u);
    g_push(0);                          /* return address (cdecl: the size stays) */
    sub_0024EDF0();
    obj = va_ok(g_eax) ? g_eax : 0u;
    g_restore(&r);
    if (obj)
        memset((void *)XBOX_PTR(obj), 0, 0x40u);
    AcquireSRWLockExclusive(&s_lock);
    for (k = 0; k < 4 && obj && !m; k++)
        if (s_media[k].kind == VO_FREE)
            m = &s_media[k];
    if (m) {
        memset(m, 0, sizeof *m);
        m->va = obj;
        m->kind = a[0] == MIC_TYPE ? VO_MIC : VO_HEAD;
        m->refs = 1;
        m->cb = a[4];
        m->ctx = a[5];
        MEM32(obj) = MEDIA_VTABLE;
        MEM32(obj + 0x0Cu) = 1u;
        MEM32(obj + 0x10u) = a[4];
        MEM32(obj + 0x14u) = a[5];
    }
    ReleaseSRWLockExclusive(&s_lock);
    MEM32(a[6]) = m ? obj : 0u;
    g_eax = m ? 0u : 0x8007000Eu;       /* E_OUTOFMEMORY */
    fprintf(stderr, "[VOICE] the game's voice engine opens the %s on port %u: %s\n", a[0] == MIC_TYPE ? "microphone"
            : "headphone", a[1], m ? "ours" : "none left");
    fflush(stderr);
    return 1;
}

int voice_process(uint32_t self, uint32_t in, uint32_t out)
{
    Media *m;
    int done = 0;
    if (!voice_on())
        return 0;
    AcquireSRWLockExclusive(&s_lock);
    m = media_of(self);
    if (m) {
        const uint32_t pk = m->kind == VO_MIC ? (out ? out : in) : (in ? in : out);
        int k;
        done = 1;
        if (va_ok(pk) && m->nq < 4) {
            for (k = 0; k < 6; k++)
                m->q[m->nq][k] = MEM32(pk + 4u * (uint32_t)k);
            m->nq++;
            g_eax = 0u;
        } else
            g_eax = 0x800700AAu;        /* busy, as XAPI says with no free slot */
    }
    ReleaseSRWLockExclusive(&s_lock);
    return done;
}

int voice_release(uint32_t self)
{
    Media *m;
    int done = 0;
    if (!voice_on())
        return 0;
    AcquireSRWLockExclusive(&s_lock);
    m = media_of(self);
    if (m) {
        done = 1;
        m->refs = m->refs > 0 ? m->refs - 1 : 0;
        g_eax = (uint32_t)m->refs;
        if (!m->refs)
            m->kind = VO_FREE;          /* its guest bytes stay (64, once a talker) */
    }
    ReleaseSRWLockExclusive(&s_lock);
    return done;
}

/* 20 ms of the microphone for XHV: what the gate lets through, silence else. */
static void mic_packet(int16_t *out)
{
    int16_t test[MIC_PACKET];
    int i;
    if (test_sound(test, MIC_PACKET))
        cap_put(test, MIC_PACKET);
    memset(out, 0, 2u * MIC_PACKET);
    AcquireSRWLockExclusive(&s_lock);
    if (s_cap_w - s_rd > MIC_HZ && s_rd_end == UINT64_MAX)
        s_rd = s_cap_w - MIC_HZ / 4;    /* a second behind (the device's clock against this one): caught up */
    for (i = 0; i < MIC_PACKET && s_rd < s_cap_w && s_rd < s_rd_end; i++) {
        const float v = (float)s_cap[s_rd++ % CAP_LEN] * s_mic_gain;
        out[i] = (int16_t)(v > 32000.0f ? 32000.0f : v < -32000.0f ? -32000.0f : v);
    }
    ReleaseSRWLockExclusive(&s_lock);
}

/* Completes a stand-in's first waiting packet (in the DPC; no lock held across the guest call: XHV hands the packet
 * back through Process). */
static void complete_one(int kind)
{
    uint32_t pk[6], cb = 0, ctx = 0;
    int i, have = 0;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < 4 && !have; i++)
        if (s_media[i].kind == kind && s_media[i].nq > 0) {
            Media *m = &s_media[i];
            memcpy(pk, m->q[0], sizeof pk);
            memmove(m->q[0], m->q[1], sizeof m->q[0] * (size_t)(m->nq - 1));
            m->nq--;
            cb = m->cb;
            ctx = m->ctx;
            have = 1;
        }
    ReleaseSRWLockExclusive(&s_lock);
    if (!have || !va_ok(pk[0]))
        return;
    if (kind == VO_MIC) {
        int16_t pcm[MIC_PACKET];
        mic_packet(pcm);
        memcpy((void *)XBOX_PTR(pk[0]), pcm, pk[1] < sizeof pcm ? pk[1] : sizeof pcm);
        s_n_mic++;
    } else
        s_n_head++;                     /* the headphone's sound is the DSP's, silent here: thrown away */
    if (va_ok(pk[2]))
        MEM32(pk[2]) = pk[1];
    if (va_ok(pk[3]))
        MEM32(pk[3]) = 0u;
    if (cb == 0x0043677Cu || cb == 0x00436793u) {
        GRegs r;
        g_save(&r);
        g_push(0u);                     /* status: done */
        g_push(pk[4]);                  /* the packet's context */
        g_push(ctx);                    /* the stream's context (the talker) */
        g_push(0u);                     /* return address, popped by the callee */
        if (cb == 0x0043677Cu)
            sub_0043677C();
        else
            sub_00436793();
        g_restore(&r);
    }
}

void voice_pump(void)
{
    if (!voice_on())
        return;
    complete_one(VO_MIC);
    complete_one(VO_HEAD);
}

void voice_encoded(void)
{
    s_n_enc++;
}

/* ==== which channel we talk on: the game asks for each, by White held (everyone) or not (the team) ==== */

uint32_t voice_channel_begin(uint32_t player)
{
    uint32_t pad, rec, was;
    if (!voice_on() || player > 1u)
        return 0;
    pad = MEM32(PAD_RECS + 4u * player);
    rec = va_ok(pad) ? MEM32(pad + 8u) : 0u;
    if (!va_ok(rec))
        return 0;
    was = MEM32(rec + 4u);
    MEM32(rec + 4u) = s_chan == GATE_WORLD || gm_no_teams() ? was | PAD_WHITE : was & ~PAD_WHITE;
    return (was & PAD_WHITE) ? rec | 1u : rec;      /* the record is 4-byte aligned */
}

void voice_channel_end(uint32_t token)
{
    const uint32_t rec = token & ~3u;
    if (rec)
        MEM32(rec + 4u) = token & 1u ? MEM32(rec + 4u) | PAD_WHITE : MEM32(rec + 4u) & ~PAD_WHITE;
}

/* ==== what arrives ==== */

/* A VoiceD message (the game thread): 10 bytes at +0x34, the speaker's machine +0x3E and player there +0x40, the
 * channel +0x44. The game has passed it on to the machines it relays for; its own playing of it needs Xbox Live. XHV
 * knows System Link's players as their slot (the machine's +0x14) + 10 (0x0028BD90). */
void voice_received(uint32_t msg)
{
    const int n = (int8_t)MEM8(MACHINE_COUNT);
    uint32_t conker, engine, e = 0;
    uint16_t uid;
    int k, j, id;
    GRegs r;
    if (!voice_on() || !va_ok(msg) || MEM32(GAME_TYPE) != 2u)
        return;
    uid = MEM16(msg + 0x3Eu);
    j = (int)MEM32(msg + 0x40u);
    conker = MEM32(ENGINE);
    engine = va_ok(conker) ? MEM32(conker + 0x14u) : 0u;
    if (j < 0 || j > 1 || !va_ok(engine))
        return;
    for (k = 0; k < n && k < 15 && !e; k++)
        if (MEM16(MACHINES + 0xA50u * (uint32_t)k + 0x9D8u) == uid)
            e = MACHINES + 0xA50u * (uint32_t)k;
    if (!e)
        return;
    id = (int8_t)MEM8(e + 0x14u + (uint32_t)j) + 10;
    s_n_rx++;
    AcquireSRWLockExclusive(&s_lock);
    {
        Talker *t = talker_of(id, 1);
        t->slot = (int32_t)MEM32(e + 0xA3Cu + 4u * (uint32_t)j);
        t->chan = MEM8(msg + 0x44u);
        if (!t->heard)
            t->heard = GetTickCount();
    }
    ReleaseSRWLockExclusive(&s_lock);
    g_save(&r);
    g_push(10u);
    g_push(msg + 0x34u);
    g_push(0u);
    g_push((uint32_t)(id >> 31));
    g_push((uint32_t)id);
    g_push(engine);
    g_push(0u);                         /* return address; stdcall: the callee pops */
    sub_0043441B();
    if (g_eax) {
        static int said;
        if (said++ < 3)
            fprintf(stderr, "[VOICE] XHV refused a packet of talker %d: 0x%08X\n", id, g_eax);
    }
    g_restore(&r);
}

void voice_decoded(uint32_t talker)
{
    uint32_t pcm;
    int id, i;
    Talker *t;
    if (!voice_on() || !va_ok(talker) || !va_ok(pcm = MEM32(talker + 0x24u)))
        return;
    id = (int)MEM32(talker);
    s_n_dec++;
    AcquireSRWLockExclusive(&s_lock);
    t = talker_of(id, 1);
    t->heard = GetTickCount() ? GetTickCount() : 1u;
    if (t->w - t->r > RING - 2u * OUT_PACKET)
        t->r = t->w - PREBUF;           /* nothing plays it, or far behind: the newest */
    for (i = 0; i < OUT_PACKET; i++)
        t->pcm[t->w++ % RING] = (int16_t)MEM16(pcm + 2u * (uint32_t)i);
    ReleaseSRWLockExclusive(&s_lock);
}
