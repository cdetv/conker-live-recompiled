/* Native Linux build (N3.10): <shobjidl.h>. Its folder dialog (IFileOpenDialog)
 * is Windows-only in overlay.cpp; Linux asks SDL's (conker_pick_folder,
 * winui_posix.h). Nothing else is needed from it. */
#ifndef CONKER_POSIX_SHOBJIDL_H
#define CONKER_POSIX_SHOBJIDL_H
#include "windows.h"
#endif
