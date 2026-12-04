/*
 * The data folder of native Linux's AppImage (to-do 346, SPEC 9.8): where
 * game/, decensor/, userdata/ (the default save folder) and the texture
 * packs are kept instead of next to the binary. src/compat/data_dir_posix.c.
 * Linux only: Windows and the tarball keep them next to the binary.
 */
#ifndef CONKER_DATA_DIR_H
#define CONKER_DATA_DIR_H

#ifndef _WIN32
/* The AppImage's data folder ('/' separators, no trailing one), or NULL:
 * not started from inside an AppImage (the tarball). */
const char *conker_data_dir(void);
#endif

#endif
