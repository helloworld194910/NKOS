#include <sched_bench_workload.h>
#include <stdio.h>
#include <ulib.h>

static void
run_job(uint32_t iterations)
{
    volatile uint32_t value = 1;
    for (uint32_t i = 0; i < iterations; i++) {
        value = value * 1664525U + 1013904223U;
    }
}

int
main(void)
{
    int pids[SCHED_BENCH_JOBS] = {0};
    unsigned int reaped = 0;
    unsigned int failed_job = 0;
    const char *failure;

    for (unsigned int job = 0; job < SCHED_BENCH_JOBS; job++) {
        int pid = fork();
        if (pid == 0) {
            run_job(sched_bench_work(job));
            exit(0);
        }
        if (pid < 0) {
            failed_job = job;
            failure = "fork";
            goto failed;
        }
        pids[job] = pid;
    }

    for (unsigned int job = 0; job < SCHED_BENCH_JOBS; job++) {
        int status;
        if (waitpid(pids[job], &status) != 0) {
            failed_job = job;
            failure = "waitpid";
            goto failed;
        }
        reaped++;
        if (status != 0) {
            failed_job = job;
            failure = "child exit";
            goto failed;
        }
    }

    for (unsigned int job = 0; job < SCHED_BENCH_JOBS; job++) {
        cprintf("BENCH_JOB job=%u pid=%d work=%u\n",
                job, pids[job], sched_bench_work(job));
    }
    cprintf("BENCH_USER OK count=%u\n", (unsigned int)SCHED_BENCH_JOBS);
    return 0;

failed:
    for (unsigned int job = reaped; job < SCHED_BENCH_JOBS; job++) {
        if (pids[job] > 0) {
            kill(pids[job]);
            waitpid(pids[job], NULL);
        }
    }
    cprintf("BENCH_USER FAIL job=%u operation=%s\n", failed_job, failure);
    return 1;
}
