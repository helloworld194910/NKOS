#include <stdio.h>
#include <monitor.h>
#include <kmalloc.h>
#include <assert.h>


// Initialize monitor.
void     
monitor_init (monitor_t * mtp, size_t num_cv) {
    int i;
    assert(num_cv>0);
    mtp->next_count = 0;
    mtp->cv = NULL;
    sem_init(&(mtp->mutex), 1); //unlocked
    sem_init(&(mtp->next), 0);
    mtp->cv =(condvar_t *) kmalloc(sizeof(condvar_t)*num_cv);
    assert(mtp->cv!=NULL);
    for(i=0; i<num_cv; i++){
        mtp->cv[i].count=0;
        sem_init(&(mtp->cv[i].sem),0);
        mtp->cv[i].owner=mtp;
    }
}

// Free monitor.
void
monitor_free (monitor_t * mtp, size_t num_cv) {
    kfree(mtp->cv);
}

//lab7 function1 2413921
void
cond_wait(condvar_t *cv) {
    monitor_t *monitor = cv->owner;
    ++cv->count;
    // A suspended signaler has priority over new monitor entrants.
    up(monitor->next_count > 0 ? &monitor->next : &monitor->mutex);
    down(&cv->sem);
    --cv->count;
}

void
cond_signal(condvar_t *cv) {
    if (cv->count == 0) {
        return;
    }
    monitor_t *monitor = cv->owner;
    ++monitor->next_count;
    // Transfer the monitor directly to one waiter and suspend this signaler.
    up(&cv->sem);
    down(&monitor->next);
    --monitor->next_count;
}
