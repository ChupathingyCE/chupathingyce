/* Windows <direct.h>, then the game's file-name wrappers
(halo_windows_file_names.h) */

#include_next <direct.h>

#ifndef getcwd
#define getcwd _getcwd
#endif
#ifndef chdir
#define chdir _chdir
#endif
#ifndef mkdir
#define mkdir _mkdir
#endif
#ifndef rmdir
#define rmdir _rmdir
#endif

#include "halo_windows_file_names.h"
