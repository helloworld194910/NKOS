#include <assert.h>
#include <rcu.h>
#include <sync.h>

// Lab7 Challenge 2, 2413921. One writer drains one retired epoch at a time.
void
rcu_init(rcu_domain_t *rcu, void *initial) {
    rcu->published = initial;
    rcu->epoch = 0;
    rcu->readers[0] = rcu->readers[1] = 0;
    rcu->draining = 0;
    sem_init(&rcu->drained, 0);
    sem_init(&rcu->writers, 1);
}

const void *
rcu_read_lock(rcu_domain_t *rcu, unsigned int *epoch) {
    bool intr_flag;
    local_intr_save(intr_flag);
    *epoch = rcu->epoch;
    ++rcu->readers[*epoch];
    const void *snapshot = rcu->published;
    local_intr_restore(intr_flag);
    return snapshot;
}

void
rcu_read_unlock(rcu_domain_t *rcu, unsigned int epoch) {
    bool intr_flag;
    local_intr_save(intr_flag);
    assert(epoch < 2 && rcu->readers[epoch] > 0);
    if (--rcu->readers[epoch] == 0 && epoch != rcu->epoch && rcu->draining) {
        rcu->draining = 0;
        up(&rcu->drained);
    }
    local_intr_restore(intr_flag);
}

void *
rcu_replace(rcu_domain_t *rcu, void *replacement) {
    down(&rcu->writers);
    bool intr_flag;
    local_intr_save(intr_flag);
    void *retired = rcu->published;
    assert(replacement == NULL || replacement != retired);

    unsigned int old_epoch = rcu->epoch;
    assert(rcu->readers[old_epoch ^ 1] == 0 && !rcu->draining);
    rcu->published = replacement;
    rcu->epoch ^= 1;
    bool wait = rcu->readers[old_epoch] != 0;
    rcu->draining = wait;
    local_intr_restore(intr_flag);

    if (wait) {
        down(&rcu->drained);
    }
    up(&rcu->writers);
    return retired;
}
