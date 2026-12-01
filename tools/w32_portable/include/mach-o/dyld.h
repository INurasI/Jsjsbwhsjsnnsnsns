/* Portable stand-in for Darwin's <mach-o/dyld.h>: the path of the running executable, from /proc. */
#pragma once
#include <stdint.h>
#include <unistd.h>

static inline int _NSGetExecutablePath(char *buf, uint32_t *size) {
    ssize_t n = readlink("/proc/self/exe", buf, (size_t)*size - 1);
    if (n < 0) return -1;
    buf[n] = 0;
    return 0;
}
