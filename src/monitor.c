#include "common.h"

void mon_init(monitor_t *m)
{
    if (sem_init(&m->mutex, 1, 1) == -1) die("sem_init(mon.mutex)");
    if (sem_init(&m->next, 1, 0) == -1)  die("sem_init(mon.next)");
    m->next_count = 0;
}

void mon_destroy(monitor_t *m)
{
    sem_destroy(&m->mutex);
    sem_destroy(&m->next);
}

void mon_enter(monitor_t *m)
{
    sem_P(&m->mutex);
}

void mon_leave(monitor_t *m)
{
    if (m->next_count > 0)
        sem_V(&m->next);
    else
        sem_V(&m->mutex);
}

void cond_init(cond_t *c)
{
    if (sem_init(&c->sem, 1, 0) == -1) die("sem_init(cond)");
    c->count = 0;
}

void cond_destroy(cond_t *c)
{
    sem_destroy(&c->sem);
}

void cond_wait(monitor_t *m, cond_t *c)
{
    c->count++;
    if (m->next_count > 0)
        sem_V(&m->next);
    else
        sem_V(&m->mutex);
    sem_P(&c->sem);
    c->count--;
}

void cond_signal(monitor_t *m, cond_t *c)
{
    if (c->count > 0) {
        m->next_count++;
        sem_V(&c->sem);
        sem_P(&m->next);
        m->next_count--;
    }
}
