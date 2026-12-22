#ifndef __LIBS_SCHED_BENCH_WORKLOAD_H__
#define __LIBS_SCHED_BENCH_WORKLOAD_H__

#include <defs.h>

#define SCHED_BENCH_JOBS 3
#define SCHED_BENCH_LONG_WORK 48000000U
#define SCHED_BENCH_SHORT_WORK 4800000U

static inline uint32_t
sched_bench_work(size_t job)
{
#ifdef LAB6_BENCH_SHORT_FIRST
    const size_t long_job = SCHED_BENCH_JOBS - 1;
#else
    const size_t long_job = 0;
#endif
    if (job >= SCHED_BENCH_JOBS) {
        return 0;
    }
    return job == long_job ? SCHED_BENCH_LONG_WORK : SCHED_BENCH_SHORT_WORK;
}

#endif
