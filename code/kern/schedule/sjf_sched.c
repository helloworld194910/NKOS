#include <default_sched.h>
#include <proc.h>
#include <sched_bench.h>
#include <sched_bench_workload.h>

//lab6 Challenge 1 2411824
static void
sjf_init(struct run_queue *rq)
{
    fifo_sched_class.init(rq);
}

static void
sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    fifo_sched_class.enqueue(rq, proc);
}

static void
sjf_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    fifo_sched_class.dequeue(rq, proc);
}

static struct proc_struct *
sjf_pick_next(struct run_queue *rq)
{
    struct proc_struct *best = NULL;
    uint32_t best_work = 0;
    list_entry_t *head = &rq->run_list;

    for (list_entry_t *entry = list_next(head); entry != head; entry = list_next(entry)) {
        struct proc_struct *candidate = le2proc(entry, run_link);
        uint32_t work = sched_bench_estimate(candidate);
        if (work == 0) {
            work = SCHED_BENCH_LONG_WORK;
        }
        if (best == NULL || work < best_work) {
            best = candidate;
            best_work = work;
        }
    }
    return best;
}

static void
sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    fifo_sched_class.proc_tick(rq, proc);
}

struct sched_class sjf_sched_class = {
    .name = "SJF_scheduler",
    .init = sjf_init,
    .enqueue = sjf_enqueue,
    .dequeue = sjf_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = sjf_proc_tick,
};
