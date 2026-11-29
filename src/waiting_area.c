#include "common.h"

#include <sched.h>

static int qidx(const er_shared_t *sh, int sev)
{
    return sh->cfg.mode == MODE_SEM_FIFO ? 0 : sev - 1;
}


static int put_q(er_shared_t *sh, int s, patient_t p, wa_counters_t *c)
{
    int Q = sh->cfg.beds;
    p.qseq = sh->next_qseq++;              
    sh->q[s][sh->tail[s]] = p;
    sh->tail[s] = (sh->tail[s] + 1) % Q;   
    sh->cnt[s]++;
    sh->waiting++;
    if (sh->waiting < 0 || sh->waiting > Q) c->cap++;   
    return sh->waiting;
}


static patient_t take_q(er_shared_t *sh, int s, wa_counters_t *c)
{
    int Q = sh->cfg.beds;
    patient_t p = sh->q[s][sh->head[s]];
    sh->q[s][sh->head[s]].id = EMPTY_ID;   
    sh->head[s] = (sh->head[s] + 1) % Q;
    sh->cnt[s]--;
    sh->waiting--;
    if (sh->waiting < 0 || sh->waiting > Q) c->cap++;  
    return p;
}


static int best_queue(const er_shared_t *sh)
{
    if (sh->cfg.mode == MODE_SEM_FIFO)
        return sh->cnt[0] > 0 ? 0 : -1;
    for (int s = 0; s < NSEV; s++)
        if (sh->cnt[s] > 0) return s;
    return -1;
}


static void check_order(er_shared_t *sh, int s, const patient_t *p,
                        wa_counters_t *c)
{
    if (p->id == PILL_ID) return;
    if (p->qseq < sh->last_qseq[s]) c->fifo++;    
    sh->last_qseq[s] = p->qseq;
    if (sh->cfg.mode != MODE_SEM_FIFO)
        for (int k = 0; k < s; k++)                
            if (sh->cnt[k] > 0) c->prio++;          
}


static void age_minor(er_shared_t *sh, long long now, wa_counters_t *c)
{
    if (sh->cfg.aging_ms <= 0) return;
    if (sh->cfg.mode != MODE_SEM && sh->cfg.mode != MODE_MONITOR) return;
    long long limit = sh->cfg.aging_ms * 1000000LL;
    while (sh->cnt[2] > 0) {
        patient_t *h = &sh->q[2][sh->head[2]];      
        if (h->id == PILL_ID || now - h->arrival_ns <= limit) break;
        patient_t p = take_q(sh, 2, c);
        put_q(sh, 1, p, c);                       
        c->promoted++;
    }
}


static patient_t remove_best(er_shared_t *sh, long long now,
                             wa_counters_t *c)
{
    age_minor(sh, now, c);
    int s = best_queue(sh);
    if (s < 0) {                     
        c->invalid++;
        patient_t none = { .id = EMPTY_ID };
        return none;
    }
    patient_t p = take_q(sh, s, c);
    check_order(sh, s, &p, c);
    return p;
}


static void sem_admit(er_shared_t *sh, const patient_t *p,
                      wa_counters_t *c, int *waiting_after)
{
    sem_P(&sh->empty);                      
    sem_P(&sh->mutex);                       
    *waiting_after = put_q(sh, qidx(sh, p->severity), *p, c);
    sem_V(&sh->mutex);                     
    sem_V(&sh->full);                        


static void sem_next(er_shared_t *sh, patient_t *out, long long *start,
                     wa_counters_t *c)
{
    sem_P(&sh->full);                          
    sem_P(&sh->mutex);
    *start = now_ns();
    *out = remove_best(sh, *start, c);         
    sem_V(&sh->mutex);
    sem_V(&sh->empty);                        
}






static void mon_admit(er_shared_t *sh, const patient_t *p,
                      wa_counters_t *c, int *waiting_after)
{
    mon_enter(&sh->mon);
    while (sh->waiting == sh->cfg.beds)     
        cond_wait(&sh->mon, &sh->not_full);
    *waiting_after = put_q(sh, qidx(sh, p->severity), *p, c);
    cond_signal(&sh->mon, &sh->not_empty);  
    mon_leave(&sh->mon);
}


static void mon_next(er_shared_t *sh, patient_t *out, long long *start,
                     wa_counters_t *c)
{
    mon_enter(&sh->mon);
    while (sh->waiting == 0)                  
        cond_wait(&sh->mon, &sh->not_empty);
    *start = now_ns();
    *out = remove_best(sh, *start, c);       
    cond_signal(&sh->mon, &sh->not_full);      
    mon_leave(&sh->mon);
}


static void nosync_admit(er_shared_t *sh, const patient_t *p,
                         wa_counters_t *c, int *waiting_after)
{
    int Q = sh->cfg.beds;
    for (int r = 0; r < NOSYNC_RETRIES && sh->waiting >= Q; r++)
        sleep_us(NOSYNC_POLL_US);           

    int s = qidx(sh, p->severity);
    int t = sh->tail[s];                      
    sched_yield();                       
    patient_t np = *p;
    np.qseq = sh->next_qseq++;
    sh->q[s][t] = np;                         
    sh->tail[s] = (t + 1) % Q;
    sh->cnt[s]++;
    int w = sh->waiting;                       
    sched_yield();
    sh->waiting = w + 1;
    if (w + 1 < 0 || w + 1 > Q) c->cap++;
    *waiting_after = w + 1;
}


static int nosync_next(er_shared_t *sh, patient_t *out, long long *start,
                       wa_counters_t *c)
{
    int Q = sh->cfg.beds;
    for (int r = 0; r < NOSYNC_RETRIES && sh->waiting <= 0; r++)
        sleep_us(NOSYNC_POLL_US);
    if (sh->waiting <= 0) return 0;         

    *start = now_ns();
    int s = best_queue(sh);
    if (s < 0) {                             
        sh->waiting--;
        c->invalid++;
        return 0;
    }
    int h = sh->head[s];                     
    patient_t p = sh->q[s][h];                
    sched_yield();                            
    sh->q[s][h].id = EMPTY_ID;              
    sh->head[s] = (h + 1) % Q;
    sh->cnt[s]--;
    int w = sh->waiting;
    sched_yield();
    sh->waiting = w - 1;
    if (w - 1 < 0 || w - 1 > Q) c->cap++;
    if (p.id == EMPTY_ID) {                  
        c->invalid++;
        return 0;
    }
    check_order(sh, s, &p, c);
    *out = p;
    return 1;
}



void wa_admit(er_shared_t *sh, const patient_t *p, wa_counters_t *c,
              int *waiting_after)
{
    switch (sh->cfg.mode) {
    case MODE_NOSYNC:  nosync_admit(sh, p, c, waiting_after); break;
    case MODE_MONITOR: mon_admit(sh, p, c, waiting_after);    break;
    default:           sem_admit(sh, p, c, waiting_after);    break;
    }
}


int wa_next(er_shared_t *sh, patient_t *out, long long *start_ns,
            wa_counters_t *c)
{
    switch (sh->cfg.mode) {
    case MODE_NOSYNC:
        return nosync_next(sh, out, start_ns, c);
    case MODE_MONITOR:
        mon_next(sh, out, start_ns, c);
        break;
    default:
        sem_next(sh, out, start_ns, c);
        break;
    }
    return out->id != EMPTY_ID;
}
