#ifndef __KERN_SYNC_RCU_H__
#define __KERN_SYNC_RCU_H__

#include <sem.h>

typedef struct {
    void *published;
    unsigned int epoch;
    unsigned int readers[2];
    bool draining;
    semaphore_t drained;
    semaphore_t writers;
} rcu_domain_t;

/*
 * Single-hart thread context. Readers pair each entry with its returned epoch.
 * Published objects remain immutable and readers drop references before unlock.
 * Writers pass a fresh object (or NULL) and may reclaim the returned object.
 * A writer must not hold a read token for this domain during a replacement.
 */
void rcu_init(rcu_domain_t *rcu, void *initial);
const void *rcu_read_lock(rcu_domain_t *rcu, unsigned int *epoch);
void rcu_read_unlock(rcu_domain_t *rcu, unsigned int epoch);
void *rcu_replace(rcu_domain_t *rcu, void *replacement);

#endif
