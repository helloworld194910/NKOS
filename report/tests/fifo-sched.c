#include <assert.h>
#include <default_sched.h>
#include <proc.h>
#include <sched_bench.h>

extern int printf(const char *format, ...);
extern int puts(const char *text);

void
__panic(const char *file, int line, const char *format, ...)
{
    printf("%s:%d: %s\n", file, line, format);
    __builtin_exit(1);
}

uint32_t
sched_bench_estimate(const struct proc_struct *proc)
{
    const uint32_t work[] = {0, 30, 10, 10, 0};
    assert(proc->pid > 0 && (unsigned int)proc->pid < sizeof(work) / sizeof(work[0]));
    return work[proc->pid];
}

static void
init_tasks(struct proc_struct *tasks, unsigned int count)
{
    for (unsigned int i = 0; i < count; i++) {
        tasks[i].pid = i + 1;
        list_init(&tasks[i].run_link);
    }
}

static void
assert_dispatch(struct sched_class *policy, struct run_queue *rq, struct proc_struct *proc)
{
    unsigned int count = rq->proc_num;
    assert(policy->pick_next(rq) == proc && policy->pick_next(rq) == proc);
    assert(proc->rq == rq && rq->proc_num == count);
    policy->dequeue(rq, proc);
    assert(proc->rq == NULL && list_empty(&proc->run_link) && rq->proc_num == count - 1);
}

static void
assert_tick_keeps_state(struct sched_class *policy, struct run_queue *rq,
                        struct proc_struct *running)
{
    unsigned int count = rq->proc_num;
    running->time_slice = 1;
    for (int tick = 0; tick <= MAX_TIME_SLICE; tick++) {
        policy->proc_tick(rq, running);
        assert(running->need_resched == 0 && running->time_slice == 1);
    }
    running->need_resched = 1;
    policy->proc_tick(rq, running);
    assert(running->need_resched == 1 && running->time_slice == 1);
    assert(rq->proc_num == count);
}

static void
test_fifo(void)
{
    struct sched_class *fifo = &fifo_sched_class;
    struct run_queue rq = {.max_time_slice = 7};
    struct proc_struct tasks[3] = {0};
    fifo->init(&rq);
    init_tasks(tasks, 3);
    assert(fifo->pick_next(&rq) == NULL && rq.max_time_slice == 7);

    for (unsigned int i = 0; i < 3; i++) {
        fifo->enqueue(&rq, &tasks[i]);
    }
    fifo->enqueue(&rq, &tasks[0]);
    assert(rq.proc_num == 3 && tasks[0].time_slice == 0);
    assert_dispatch(fifo, &rq, &tasks[0]);
    assert_tick_keeps_state(fifo, &rq, &tasks[0]);
    fifo->enqueue(&rq, &tasks[0]);
    assert_dispatch(fifo, &rq, &tasks[1]);
    assert_dispatch(fifo, &rq, &tasks[2]);
    assert_dispatch(fifo, &rq, &tasks[0]);
    assert(fifo->pick_next(&rq) == NULL && rq.proc_num == 0);
    puts("FIFO order, requeue, ownership and non-preemptive tick: PASS");
}

static void
test_sjf(void)
{
    struct sched_class *sjf = &sjf_sched_class;
    struct run_queue rq = {0};
    struct proc_struct tasks[4] = {0};
    sjf->init(&rq);
    init_tasks(tasks, 4);
    assert(sjf->pick_next(&rq) == NULL);

    sjf->enqueue(&rq, &tasks[0]);
    assert_dispatch(sjf, &rq, &tasks[0]);
    sjf->enqueue(&rq, &tasks[1]);
    sjf->enqueue(&rq, &tasks[2]);
    assert_tick_keeps_state(sjf, &rq, &tasks[0]);
    assert_dispatch(sjf, &rq, &tasks[1]);
    assert_dispatch(sjf, &rq, &tasks[2]);

    sjf->enqueue(&rq, &tasks[3]); // Unknown estimate.
    sjf->enqueue(&rq, &tasks[0]);
    sjf->enqueue(&rq, &tasks[2]);
    sjf->enqueue(&rq, &tasks[1]);
    assert(list_next(&rq.run_list) == &tasks[3].run_link);
    assert_dispatch(sjf, &rq, &tasks[2]);
    assert_dispatch(sjf, &rq, &tasks[1]);
    assert_dispatch(sjf, &rq, &tasks[0]);
    assert_dispatch(sjf, &rq, &tasks[3]);
    tasks[0].pid = 4;  // Two unestimated tasks fall back to arrival order.
    sjf->enqueue(&rq, &tasks[3]);
    sjf->enqueue(&rq, &tasks[0]);
    assert_dispatch(sjf, &rq, &tasks[3]);
    assert_dispatch(sjf, &rq, &tasks[0]);
    assert(sjf->pick_next(&rq) == NULL);
    puts("SJF shortest job, stable ties, unknown estimates and non-preemptive tick: PASS");
}

int
main(void)
{
    test_fifo();
    test_sjf();
    return 0;
}
