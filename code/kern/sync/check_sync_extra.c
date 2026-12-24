#include <assert.h>
#include <check_sync_extra.h>
#include <kmalloc.h>
#include <proc.h>
#include <rcu.h>
#include <sched.h>
#include <stdio.h>
#include <sync_probe.h>

#if defined(LAB7_TEST_DEADLOCK) + defined(LAB7_TEST_REENTRY) + defined(LAB7_TEST_OVERLAP) > 1
#error Select one sync probe fault test
#endif

static sync_probe_lock_t probe_a;
static sync_probe_cs_t probe_section = { .name = "shared-state" };

#ifdef LAB7_TEST_DEADLOCK
static sync_probe_lock_t probe_b;
static semaphore_t holds_a, holds_b;

static int
cycle_worker(void *arg) {
    sync_probe_acquire(&probe_b);
    up(&holds_b);
    down(&holds_a);
    sync_probe_acquire(&probe_a);
    panic("cycle worker returned from second acquisition");
    return -1;
}
#endif

static int
probe_worker(void *arg) {
#ifdef LAB7_TEST_OVERLAP
    sync_probe_enter(&probe_section);
#else
    sync_probe_acquire(&probe_a);
    sync_probe_enter(&probe_section);
    sync_probe_leave(&probe_section);
    sync_probe_release(&probe_a);
#endif
    return 0;
}

void
check_sync_probe(void) {
    sync_probe_lock_init(&probe_a, "lock-A");
#ifdef LAB7_TEST_DEADLOCK
    sync_probe_lock_init(&probe_b, "lock-B");
    sem_init(&holds_a, 0);
    sem_init(&holds_b, 0);
    sync_probe_acquire(&probe_a);
    assert(kernel_thread(cycle_worker, NULL, 0) > 0);
    down(&holds_b);
    up(&holds_a);
    sync_probe_acquire(&probe_b);
    panic("deadlock test returned from second acquisition");
#elif defined(LAB7_TEST_REENTRY)
    sync_probe_acquire(&probe_a);
    sync_probe_acquire(&probe_a);
    panic("recursive lock test acquired the lock twice");
#else
    sync_probe_acquire(&probe_a);
    sync_probe_enter(&probe_section);
    int pid = kernel_thread(probe_worker, NULL, 0);
    assert(pid > 0);
#ifdef LAB7_TEST_OVERLAP
    do_wait(pid, NULL);
    panic("overlap test entered an occupied critical section");
#else
    // Give the worker a turn while this thread holds the lock.
    do_sleep(1);
    assert(find_proc(pid)->sync_waiting_for == &probe_a);
    sync_probe_leave(&probe_section);
    sync_probe_release(&probe_a);
    int status;
    assert(do_wait(pid, &status) == 0 && status == 0);
    cprintf("[sync-probe] contention and ownership transfer: PASS\n");
#endif
#endif
}

struct rcu_payload {
    unsigned int version;
    unsigned int checksum;
};

static rcu_domain_t test_rcu;
static semaphore_t old_readers_ready, writer_done;
static bool reclaimed;

struct reader_test {
    semaphore_t release;
    semaphore_t finished;
};

static struct rcu_payload *
make_payload(unsigned int version) {
    struct rcu_payload *payload = kmalloc(sizeof(*payload));
    assert(payload != NULL);
    payload->version = version;
    payload->checksum = version * 10 + 7;
    return payload;
}

static int
old_reader(void *arg) {
    struct reader_test *test = arg;
    unsigned int epoch;
    const struct rcu_payload *old = rcu_read_lock(&test_rcu, &epoch);
    assert(old->version == 1 && old->checksum == 17);
    up(&old_readers_ready);
    down(&test->release);
    assert(!reclaimed && old->version == 1 && old->checksum == 17);
    rcu_read_unlock(&test_rcu, epoch);
    up(&test->finished);
    return 0;
}

static int
rcu_writer(void *arg) {
    struct rcu_payload *old = rcu_replace(&test_rcu, make_payload(2));
    assert(old->version == 1 && old->checksum == 17);
    kfree(old);
    reclaimed = 1;
    up(&writer_done);
    return 0;
}

void
check_rcu(void) {
    struct reader_test readers[2];
    int pids[2];
    sem_init(&old_readers_ready, 0);
    sem_init(&writer_done, 0);
    reclaimed = 0;
    rcu_init(&test_rcu, make_payload(1));
    for (int i = 0; i < 2; ++i) {
        sem_init(&readers[i].release, 0);
        sem_init(&readers[i].finished, 0);
        pids[i] = kernel_thread(old_reader, &readers[i], 0);
        assert(pids[i] > 0);
    }
    down(&old_readers_ready);
    down(&old_readers_ready);

    int writer_pid = kernel_thread(rcu_writer, NULL, 0);
    assert(writer_pid > 0);
    do_sleep(1);
    unsigned int epoch;
    const struct rcu_payload *latest = rcu_read_lock(&test_rcu, &epoch);
    assert(latest->version == 2 && latest->checksum == 27 && !reclaimed);
    cprintf("[rcu] published v2 while two v1 readers held snapshots\n");

    up(&readers[0].release);
    down(&readers[0].finished);
    assert(!reclaimed && !try_down(&writer_done));
    cprintf("[rcu] first v1 reader left, reclamation still deferred\n");

    up(&readers[1].release);
    down(&readers[1].finished);
    down(&writer_done);
    assert(reclaimed && latest->version == 2 && latest->checksum == 27);
    cprintf("[rcu] v1 reclaimed while a v2 reader was still active\n");
    rcu_read_unlock(&test_rcu, epoch);

    assert(do_wait(writer_pid, NULL) == 0);
    for (int i = 0; i < 2; ++i) {
        assert(do_wait(pids[i], NULL) == 0);
    }
    struct rcu_payload *retired = rcu_replace(&test_rcu, make_payload(3));
    assert(retired->version == 2);
    kfree(retired);
    retired = rcu_replace(&test_rcu, NULL);
    assert(retired->version == 3);
    kfree(retired);
    assert(rcu_read_lock(&test_rcu, &epoch) == NULL);
    rcu_read_unlock(&test_rcu, epoch);
    cprintf("[rcu] grace period and epoch reuse: PASS\n");
}
