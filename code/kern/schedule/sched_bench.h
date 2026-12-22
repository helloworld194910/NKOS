#ifndef __KERN_SCHEDULE_SCHED_BENCH_H__
#define __KERN_SCHEDULE_SCHED_BENCH_H__

#include <defs.h>

struct proc_struct;

#ifdef LAB6_SCHED_BENCH
void sched_bench_begin(int parent_pid);
void sched_bench_on_ready(const struct proc_struct *proc);
void sched_bench_on_dispatch(const struct proc_struct *proc);
void sched_bench_on_exit(const struct proc_struct *proc);
void sched_bench_report(void);
#endif
uint32_t sched_bench_estimate(const struct proc_struct *proc);

#endif
