/* Photo mode's short list of poses (to-do 515; the user 2026-12-25: "A short list with proper names; any animation
 * through the console"). The clips are Conker's own (characters\conker\Single). The first group is in his everyday
 * package; the rest are in one or a few levels' packages (from the game's package list) and show elsewhere once the
 * asset cache has them (caff_cache.c, feature "pose"). A pose whose clip isn't here is left out of the list. Left out after
 * looking at them (2026-12-26): conkswim and deathtwitchstill (the tail stands up over his head), the multiplayer
 * squirrels' sq_salute (the hand ends at his cheek). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>

#include "photo_pose_list.h"
#include "recomp_types.h"
#include "ui_text.h"

extern int conker_model_status(const char *path);   /* recomp_manual.c: -1 = neither loaded nor carved */

static const PhotoPose s_poses[] = {
    { N_("Standing"), "stance", 50.0f },
    { N_("Looking around"), "stancelookaround", 50.0f },
    { N_("Scratching"), "idlescratch", 50.0f },
    { N_("Reading"), "readspornmag", 50.0f },
    { N_("Juggling"), "juggletrick1", 50.0f },
    { N_("Sitting"), "idlysitting", 50.0f },
    { N_("Sneaking"), "sneak_forward", 25.0f },
    { N_("Walking"), "walk", 25.0f },
    { N_("Running"), "run", 25.0f },
    { N_("Jumping"), "jump_pt2", 50.0f },
    { N_("Tail spin"), "spin_jump", 50.0f },
    { N_("Hanging"), "hangstance", 50.0f },
    { N_("Waving"), "waves", 50.0f },
    { N_("Shrugging"), "shrugs", 50.0f },
    { N_("Pointing"), "fingerpoint", 50.0f },
    { N_("Thinking"), "headscratch", 50.0f },
    { N_("Cowering"), "conkstaycower", 50.0f },
    { N_("Dancing 1"), "dance1", 50.0f },
    { N_("Dancing 2"), "dance2", 50.0f },
    { N_("Dancing 3"), "dance3", 50.0f },
    { N_("Hungover"), "hungoverstance", 50.0f },
    { N_("The One's stance"), "matrixstance2", 50.0f },
};
#define N_POSES ((int)(sizeof s_poses / sizeof s_poses[0]))
static volatile LONG s_here;            /* bit i: pose i's clip is here */

const PhotoPose *photo_pose_at(int i)
{
    return i >= 0 && i < N_POSES ? &s_poses[i] : NULL;
}

int photo_pose_here(int i)
{
    return i >= 0 && i < N_POSES && (s_here >> i & 1);
}

void photo_pose_list_frame(void)
{
    static uint32_t level = 0xFFFFFFFFu;
    static ULONGLONG at;
    const uint32_t now_level = MEM32(0x007FA1F8u);
    const ULONGLONG now = GetTickCount64();
    LONG here = 0;

    if (now_level == level && now - at < 10000u)
        return;
    level = now_level;
    at = now;
    for (int i = 0; i < N_POSES; i++) {
        char path[160];
        snprintf(path, sizeof path, "aid\\anim\\characters\\conker\\Single\\%s\\default.rba", s_poses[i].clip);
        if (conker_model_status(path) != -1)
            here |= 1L << i;
    }
    if (InterlockedExchange(&s_here, here) != here)
        fprintf(stderr, "[POSE] level 0x%02X has the poses 0x%07lX\n", now_level, (unsigned long)here);
}
