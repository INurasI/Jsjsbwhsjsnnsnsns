/* Force-included in every runtime and generated file built for Linux (clang -include). Each line replaces one
 * Darwin-only piece with its nearest Linux equivalent; nothing here changes what the runtime does on a Mac.
 *   _GNU_SOURCE            fnmatch's FNM_CASEFOLD
 *   sys/vfs.h              statfs (Darwin: sys/mount.h)
 *   st_birthtime           st_ctim: Linux has no birth time, so this is the last status change, not the creation time
 *   MADV_FREE_*            MADV_NORMAL: advisory, the mapping is unchanged; pages are kept rather than released early
 */
#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/mman.h>
#ifndef MADV_FREE_REUSE
#define MADV_FREE_REUSE MADV_NORMAL
#endif
#ifndef MADV_FREE_REUSABLE
#define MADV_FREE_REUSABLE MADV_NORMAL
#endif
#define st_birthtime st_ctim.tv_sec
