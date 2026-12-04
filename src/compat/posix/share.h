/* Native Linux build: <share.h>'s sharing modes for _fsopen (ignored: POSIX
 * files are always shared). */
#ifndef CONKER_POSIX_SHARE_H
#define CONKER_POSIX_SHARE_H
#define _SH_DENYRW 0x10
#define _SH_DENYWR 0x20
#define _SH_DENYRD 0x30
#define _SH_DENYNO 0x40
#endif
