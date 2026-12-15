/* The count that a profiler timer reads. The original game reads the processor cycles. The native client reads the counter of the
 * system, because ms_per_tick (1000 / the frequency of that counter) only fits its ticks. With the cycles, a timer shows about 300
 * times too much. */
#ifndef SR_PROFILER_TICKS_H
#define SR_PROFILER_TICKS_H

#include <intrin.h>
#include <stdint.h>

#ifdef SR_CLIENT_NATIVE
#include "sr_os.h"

static __inline uint64_t profiler_ticks(void)
{
    int64_t count = 0;

    os_qpc(&count);
    return (uint64_t)count;
}
#else
#define profiler_ticks() ((uint64_t)__rdtsc())
#endif

#endif /* SR_PROFILER_TICKS_H */
