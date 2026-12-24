#include <assert.h>
#include <kmonitor.h>
#include <proc.h>
#include <stdio.h>
#include <sync.h>
#include <sync_probe.h>

// Lab7 Challenge 1, 2413921. The watch graph covers monitored binary locks.
static void __attribute__((noreturn))
probe_stop(void) {
    intr_disable();
    for (;;) {
        kmonitor(NULL);
    }
}

void
sync_probe_lock_init(sync_probe_lock_t *lock, const char *name) {
    sem_init(&lock->gate, 1);
    lock->name = name;
    lock->owner = NULL;
}

void
sync_probe_acquire(sync_probe_lock_t *lock) {
    bool intr_flag;
    local_intr_save(intr_flag);
    assert(current->sync_waiting_for == NULL);
    if (lock->owner == current) {
        cprintf("[sync-probe] recursive lock: pid=%d, lock=%s\n",
                current->pid, lock->name);
        probe_stop();
    }

    // Adding current -> owner can only create a cycle that includes current.
    current->sync_waiting_for = lock;
    struct proc_struct *owner = lock->owner;
    while (owner != NULL && owner != current) {
        const sync_probe_lock_t *waiting = owner->sync_waiting_for;
        owner = waiting == NULL ? NULL : waiting->owner;
    }
    if (owner == current) {
        cprintf("[sync-probe] deadlock: wait-for cycle detected\n");
        struct proc_struct *proc = current;
        do {
            const sync_probe_lock_t *waiting = proc->sync_waiting_for;
            cprintf("  pid=%d waits for %s held by pid=%d\n",
                    proc->pid, waiting->name, waiting->owner->pid);
            proc = waiting->owner;
        } while (proc != current);
        probe_stop();
    }

    down(&lock->gate);
    assert(lock->owner == NULL || lock->owner == current);
    lock->owner = current;
    current->sync_waiting_for = NULL;
    local_intr_restore(intr_flag);
}

void
sync_probe_release(sync_probe_lock_t *lock) {
    bool intr_flag;
    local_intr_save(intr_flag);
    assert(lock->owner == current);
    wait_t *first = wait_queue_first(&lock->gate.wait_queue);
    lock->owner = first == NULL ? NULL : first->proc;
    if (first != NULL) {
        // A grant reserves the lock before the woken thread is dispatched.
        first->proc->sync_waiting_for = NULL;
    }
    up(&lock->gate);
    local_intr_restore(intr_flag);
}

void
sync_probe_enter(sync_probe_cs_t *section) {
    bool intr_flag;
    local_intr_save(intr_flag);
    if (section->occupant != NULL) {
        const char *reason = section->occupant == current ?
            "critical-section reentry" : "critical-section overlap";
        cprintf("[sync-probe] %s: %s occupied by pid=%d, entrant pid=%d\n",
                reason, section->name, section->occupant->pid, current->pid);
        probe_stop();
    }
    section->occupant = current;
    local_intr_restore(intr_flag);
}

void
sync_probe_leave(sync_probe_cs_t *section) {
    bool intr_flag;
    local_intr_save(intr_flag);
    assert(section->occupant == current);
    section->occupant = NULL;
    local_intr_restore(intr_flag);
}
