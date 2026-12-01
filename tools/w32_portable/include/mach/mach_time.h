/* Portable stand-in for Darwin's <mach/mach_time.h>, for building the Win32 runtime on Linux.
 * mach_absolute_time() counts nanoseconds here (numer/denom are 1/1), so the runtime's conversions stay correct. */
#pragma once
#include <stdint.h>
#include <time.h>

typedef struct mach_timebase_info { uint32_t numer; uint32_t denom; } mach_timebase_info_data_t;

static inline int mach_timebase_info(mach_timebase_info_data_t *info) {
    info->numer = 1;
    info->denom = 1;
    return 0;
}

static inline uint64_t mach_absolute_time(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
