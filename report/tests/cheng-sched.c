#include <assert.h>
#include <default_sched.h>
#include <proc.h>

extern int printf(const char *format, ...);
extern int vprintf(const char *format, __builtin_va_list args);
extern int puts(const char *text);

void __panic(const char *file, int line, const char *format, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, format);
    printf("%s:%d: ", file, line);
    vprintf(format, args);
    __builtin_va_end(args);
    puts("");
    __builtin_exit(1);
}

static void test_rr(void)
{
    struct sched_class *rr = &default_sched_class;
    struct run_queue rq = {0};
    struct run_queue other_rq = {0};
    struct proc_struct a = {.pid = 101};
    struct proc_struct b = {.pid = 102, .time_slice = 3};

    rr->init(&rq);
    rr->init(&other_rq);
    assert(rq.max_time_slice == MAX_TIME_SLICE);
    assert(rq.proc_num == 0 && rr->pick_next(&rq) == NULL);
    list_init(&a.run_link);
    list_init(&b.run_link);
    rr->enqueue(&rq, &a);
    rr->enqueue(&rq, &b);
    rr->enqueue(&rq, &a);
    rr->enqueue(&other_rq, &a);
    assert(rq.proc_num == 2 && other_rq.proc_num == 0);
    assert(a.rq == &rq && b.rq == &rq);
    assert(a.time_slice == MAX_TIME_SLICE && b.time_slice == 3);

    struct proc_struct *expected[] = {&a, &b, &a, &b};
    printf("RR dispatch:");
    for (unsigned int i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
        struct proc_struct *next = rr->pick_next(&rq);
        assert(next == expected[i] && rq.proc_num == 2);
        printf(" %d", next->pid);
        rr->dequeue(&rq, next);
        assert(next->rq == NULL && list_empty(&next->run_link) && rq.proc_num == 1);
        next->need_resched = 0;
        while (next->time_slice > 1) {
            rr->proc_tick(&rq, next);
            assert(next->need_resched == 0);
        }
        rr->proc_tick(&rq, next);
        rr->proc_tick(&rq, next);
        assert(next->time_slice == 0 && next->need_resched == 1);
        rr->enqueue(&rq, next);
        assert(next->time_slice == MAX_TIME_SLICE);
    }
    puts("");

    rr->dequeue(&rq, &a);
    rr->dequeue(&rq, &b);
    assert(rq.proc_num == 0 && rr->pick_next(&rq) == NULL);
    a.time_slice = MAX_TIME_SLICE + 1;
    rr->enqueue(&rq, &a);
    assert(a.time_slice == MAX_TIME_SLICE);
    rr->dequeue(&rq, &a);
    puts("RR empty queue, duplicate enqueue, timing and queue ownership: PASS");
}

static void test_stride_wrap(void)
{
    struct sched_class *stride = &stride_sched_class;
    struct run_queue rq = {0};
    struct proc_struct a = {.lab6_stride = 0xfffffffeU, .lab6_priority = 21474836U};
    struct proc_struct b = {.lab6_stride = 0xffffffffU, .lab6_priority = 1,
                            .time_slice = 3};
    struct proc_struct c = {.lab6_stride = 45, .lab6_priority = 1};

    stride->init(&rq);
    assert(rq.proc_num == 0 && stride->pick_next(&rq) == NULL);
    stride->enqueue(&rq, &a);
    stride->enqueue(&rq, &b);
    stride->enqueue(&rq, &c);
    stride->enqueue(&rq, &a);
    assert(rq.proc_num == 3 && b.time_slice == 3);
    stride->dequeue(&rq, &c);
    assert(rq.proc_num == 2 && c.rq == NULL);
    assert(c.lab6_run_pool.parent == NULL && c.lab6_run_pool.left == NULL &&
           c.lab6_run_pool.right == NULL);

    assert(stride->pick_next(&rq) == &a && a.lab6_stride == 98 && rq.proc_num == 2);
    stride->dequeue(&rq, &a);
    stride->enqueue(&rq, &a);
    assert(a.lab6_stride == 98 && stride->pick_next(&rq) == &b);
    stride->dequeue(&rq, &b);
    stride->dequeue(&rq, &a);
    assert(rq.proc_num == 0 && rq.lab6_run_pool == NULL);
    puts("Stride wrap: (0xfffffffe, 0xffffffff) -> pick A, A = 98 -> pick B: PASS");

    struct proc_struct zero = {.time_slice = 1};
    struct proc_struct high = {.lab6_priority = 0xffffffffU};
    stride->enqueue(&rq, &zero);
    assert(stride->pick_next(&rq) == &zero && zero.lab6_stride == 0x7fffffffU);
    stride->dequeue(&rq, &zero);
    stride->proc_tick(&rq, &zero);
    stride->proc_tick(&rq, &zero);
    assert(zero.time_slice == 0 && zero.need_resched == 1);
    stride->enqueue(&rq, &high);
    assert(stride->pick_next(&rq) == &high && high.lab6_stride == 1);
    stride->dequeue(&rq, &high);
    puts("Stride queue ownership, extreme weights, and time slice expiration: PASS");
}

static void test_stride_share(void)
{
    struct sched_class *stride = &stride_sched_class;
    struct run_queue rq = {0};
    struct proc_struct tasks[5] = {0};
    int count[5] = {0};

    stride->init(&rq);
    for (int i = 0; i < 5; i++) {
        tasks[i].pid = i;
        tasks[i].lab6_priority = i + 1;
        stride->enqueue(&rq, &tasks[i]);
    }
    for (int i = 0; i < 15000; i++) {
        struct proc_struct *next = stride->pick_next(&rq);
        assert(next != NULL);
        count[next->pid]++;
        stride->dequeue(&rq, next);
        stride->enqueue(&rq, next);
    }
    printf("Stride dispatches with weights 1..5:");
    for (int i = 0; i < 5; i++) {
        int difference = count[i] - 1000 * (i + 1);
        assert(difference >= -2 && difference <= 2);
        printf(" %d", count[i]);
    }
    puts(" (PASS)");
}

int main(void)
{
    test_rr();
    test_stride_wrap();
    test_stride_share();
    return 0;
}
