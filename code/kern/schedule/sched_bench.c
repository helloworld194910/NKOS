#include <sched_bench.h>

#ifdef LAB6_SCHED_BENCH
#include <assert.h>
#include <clock.h>
#include <proc.h>
#include <sched_bench_workload.h>
#include <stdio.h>

struct bench_sample {
    int pid;
    size_t ready_tick;
    size_t first_run_tick;
    size_t exit_tick;
    unsigned int first_order;
    unsigned int dispatches;
    int exit_code;
    bool exited;
};

static struct bench_sample samples[SCHED_BENCH_JOBS];
static unsigned int sample_count;
static unsigned int first_runs;
static int bench_parent_pid;
static bool overflow;

static struct bench_sample *
find_sample(int pid)
{
    for (unsigned int job = 0; job < sample_count; job++) {
        if (samples[job].pid == pid) {
            return &samples[job];
        }
    }
    return NULL;
}

void
sched_bench_begin(int parent_pid)
{
    assert(parent_pid > 0 && bench_parent_pid == 0);
    bench_parent_pid = parent_pid;
}

void
sched_bench_on_ready(const struct proc_struct *proc)
{
    if (bench_parent_pid == 0 || proc->parent == NULL ||
        proc->parent->pid != bench_parent_pid || find_sample(proc->pid) != NULL) {
        return;
    }
    if (sample_count == SCHED_BENCH_JOBS) {
        overflow = 1;
        return;
    }
    samples[sample_count++] = (struct bench_sample){
        .pid = proc->pid,
        .ready_tick = ticks,
    };
}

void
sched_bench_on_dispatch(const struct proc_struct *proc)
{
    struct bench_sample *sample = find_sample(proc->pid);
    if (sample != NULL) {
        if (sample->dispatches++ == 0) {
            sample->first_run_tick = ticks;
            sample->first_order = ++first_runs;
        }
    }
}

void
sched_bench_on_exit(const struct proc_struct *proc)
{
    struct bench_sample *sample = find_sample(proc->pid);
    if (sample != NULL && !sample->exited) {
        sample->exit_tick = ticks;
        sample->exit_code = proc->exit_code;
        sample->exited = 1;
    }
}

void
sched_bench_report(void)
{
    if (bench_parent_pid == 0) {
        return;
    }
    bool valid = !overflow && sample_count == SCHED_BENCH_JOBS;
    for (unsigned int job = 0; job < sample_count; job++) {
        const struct bench_sample *sample = &samples[job];
        if (sample->dispatches == 0 || !sample->exited || sample->exit_code != 0 ||
            sample->first_run_tick < sample->ready_tick ||
            sample->exit_tick < sample->first_run_tick) {
            valid = 0;
            cprintf("BENCH_INVALID job=%u pid=%d dispatched=%u exited=%d status=%d\n",
                    job, sample->pid, sample->dispatches, (int)sample->exited, sample->exit_code);
            continue;
        }
        cprintf("BENCH_SAMPLE job=%u pid=%d ready=%llu first=%llu exit=%llu status=%d first_order=%u dispatches=%u\n",
                job, sample->pid, sample->ready_tick, sample->first_run_tick,
                sample->exit_tick, sample->exit_code, sample->first_order, sample->dispatches);
    }
    cprintf("BENCH_KERNEL %s count=%u\n", valid ? "OK" : "FAIL", sample_count);
}
#endif

uint32_t
sched_bench_estimate(const struct proc_struct *proc)
{
#ifdef LAB6_SCHED_BENCH
    struct bench_sample *sample = find_sample(proc->pid);
    if (sample != NULL) {
        return sched_bench_work(sample - samples);
    }
#else
    (void)proc;
#endif
    return 0;
}
