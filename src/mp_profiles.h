/**
 * The multiplayer profiles' controller settings outside the multiplayer menus
 * (to-do 356; mp_profiles.c): the Advanced menu's Multiplayer > Controller tab
 * on the main menu and the story pause, where the game has no profile loaded
 * and each profile's file is the only copy (docs/game-style-menus.md 11.2).
 */
#ifndef CONKER_MP_PROFILES_H
#define CONKER_MP_PROFILES_H

#ifdef __cplusplus
extern "C" {
#endif

#define MP_PROFILES_MAX 32

typedef struct {
    char folder[128];       /* saves\<folder>\profile.bin (UTF-8) */
    char name[96];          /* as the multiplayer menu shows it (SaveMeta.xbx's Name=) */
    int scheme;             /* 0 Emily, 1 Victoria, 2 Samantha, 3 Elspeth */
    int invert;             /* Invert Y Look ticked */
    int vibration;          /* Vibration ticked */
    int aim_keys;           /* to-do 378: aim assist with the keyboard and mouse (our file; default off) */
    int aim_pad;            /* to-do 378: aim assist with a controller (our file; default on) */
} MpProfile;

/* To-do 378: a profile's aim assist values, in a small file of ours beside its profile.bin
 * (saves\<folder>\aim_assist.ini: the game's record stays the game's; the game's own delete walks the
 * folder's files, so it goes with the profile). Defaults without the file: keyboard and mouse off,
 * controller on. 1 = the file was there. */
#define MP_AIM_KEYS_DEFAULT 0
#define MP_AIM_PAD_DEFAULT  1
#define MP_AIM_HOST_DEFAULT 0
int mp_profiles_aim_read(const char *folder, int *keys, int *pad);
/* Written whole (a new file, then renamed over the old): 0 = done; otherwise err says why. */
int mp_profiles_aim_write(const char *folder, int keys, int pad, char *err, int errn);
/* X Configure's Allow Aim Assist when this profile hosts (remembered as the other Configure rows; default off). */
int mp_profiles_aim_host_read(const char *folder);
int mp_profiles_aim_host_write(const char *folder, int on, char *err, int errn);
/* To-do 407: the profile's kills of other players in System Link / online games (saves\<folder>\mp_earned.ini),
 * and the counts that earn Flame Fire and Purple Streak (the original's online kills, giacomozama's research for
 * to-do 64: 1,500 and 3,000). */
#define MP_KILLS_FLAME  1500
#define MP_KILLS_PURPLE 3000
long mp_profiles_kills_read(const char *folder);
int mp_profiles_kills_write(const char *folder, long kills, char *err, int errn);
/* To-do 404: X Configure's Allow MP Unlocks when this profile hosts (saves\<folder>\host_rules.ini; default off). */
#define MP_UNLOCKS_HOST_DEFAULT 0
int mp_profiles_unlocks_host_read(const char *folder);
int mp_profiles_unlocks_host_write(const char *folder, int on, char *err, int errn);
/* The folder of the profile the multiplayer menu shows as name (UTF-8; the first with that name, as the
 * game keeps names apart): 1 = found. */
int mp_profiles_folder_of(const char *name, char *folder, int n);

/* Every profile in <save dir>\saves whose file this game wrote (size, layout and
 * signature), sorted by name; returns how many (at most max). */
int mp_profiles_list(MpProfile *out, int max);

/* One profile's three settings written into its file, signed as the game signs
 * it (the file replaced whole). 0 = done; otherwise err says why and nothing
 * changed. */
int mp_profiles_write(const MpProfile *p, char *err, int errn);

#ifdef __cplusplus
}
#endif

#endif
