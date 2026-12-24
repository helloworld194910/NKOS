#ifndef __KERN_SYNC_SYNC_PROBE_H__
#define __KERN_SYNC_SYNC_PROBE_H__

#include <sem.h>

struct proc_struct;

typedef struct sync_probe_lock {
    semaphore_t gate;
    const char *name;
    struct proc_struct *owner;
} sync_probe_lock_t;

typedef struct {
    const char *name;
    struct proc_struct *occupant;
} sync_probe_cs_t;

void sync_probe_lock_init(sync_probe_lock_t *lock, const char *name);
void sync_probe_acquire(sync_probe_lock_t *lock);
void sync_probe_release(sync_probe_lock_t *lock);
void sync_probe_enter(sync_probe_cs_t *section);
void sync_probe_leave(sync_probe_cs_t *section);

#endif
