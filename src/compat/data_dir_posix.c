/*
 * The data folder of native Linux's AppImage (to-do 346, SPEC 9.8; user
 * 2026-12-03). The AppImage's programs sit inside it, read-only and at a new
 * place each start, so game/, decensor/, userdata/ (the default save folder,
 * and user_files_in_appdata.txt) and the texture packs are kept in the folder
 * its AppRun (release/appimage/AppRun) picked instead: conker-lr-recomp-data/
 * beside the .AppImage file, or $XDG_DATA_HOME/conker-lr-recomp
 * (~/.local/share/conker-lr-recomp) when that one can't be written. AppRun
 * names it in CONKER_DATA_DIR; the launcher reads the same variable
 * (launcher/Services/GameFolder.cs). Only when this binary is inside the
 * AppImage's APPDIR: a program another AppImage started (a file manager)
 * passes its variables on to everything it starts. Elsewhere (the tarball)
 * NULL, and those folders stay next to the binary. Our own shipped files
 * (lang/, the title logo in textures/, lib/) are always read from inside.
 */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../data_dir.h"

const char *conker_data_dir(void)
{
    /* Worked out once, at the first call (main's start, one thread). */
    static int s_done;
    static char s_dir[PATH_MAX];
    const char *data, *appdir;
    char self[PATH_MAX], inside[PATH_MAX];
    ssize_t n;
    size_t len;

    if (s_done)
        return s_dir[0] ? s_dir : NULL;
    s_done = 1;
    data = getenv("CONKER_DATA_DIR");
    appdir = getenv("APPDIR");
    if (!data || data[0] != '/' || strlen(data) >= sizeof s_dir || !appdir || appdir[0] != '/')
        return NULL;
    n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0 || !realpath(appdir, inside))
        return NULL;
    self[n] = '\0';
    len = strlen(inside);
    while (len > 1 && inside[len - 1] == '/')
        inside[--len] = '\0';
    if (strncmp(self, inside, len) != 0 || self[len] != '/') {
        fprintf(stderr, "[DATA] CONKER_DATA_DIR is set, but this binary is not inside APPDIR "
                "(%s): not used\n", inside);
        return NULL;
    }
    strcpy(s_dir, data);
    len = strlen(s_dir);
    while (len > 1 && s_dir[len - 1] == '/')
        s_dir[--len] = '\0';
    fprintf(stderr, "[DATA] the AppImage's data folder: %s\n", s_dir);
    return s_dir;
}
