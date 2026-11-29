#include "common.h"

void doctor_main(er_shared_t *sh, int d, int logfd)
{
    const config_t *cfg = &sh->cfg;
    doc_stats_t *st = &sh->doc[d];
    uint8_t *seen = sh->seen + (size_t)d * sh->ntrack;
    int idle = 0;

    for (;;) {
        patient_t p;
        long long start = 0;

        if (!wa_next(sh, &p, &start, &st->c)) {
            if (sh->producers_done && ++idle >= NOSYNC_IDLE_EXIT) break;
            continue;
        }
        idle = 0;

        if (p.id == PILL_ID) {
            st->pills++;
            break;
        }
        if (p.id < 1 || (size_t)p.id > sh->ntrack ||
            p.severity < 1 || p.severity > NSEV) {
            st->c.invalid++;
            continue;
        }

        if (seen[p.id - 1] < 255) seen[p.id - 1]++;

        int s = p.severity - 1;
        long long wait = start - p.arrival_ns;
        st->treated[s]++;
        st->wait_sum_ns[s] += wait;
        if (wait > st->wait_max_ns[s]) st->wait_max_ns[s] = wait;

        log_event_t ev = { EV_TREAT, p.id, p.severity, p.ambulance, d, 0,
                           start - sh->t0_ns, wait };
        send_event(logfd, &ev);

        if (cfg->verbose)
            vlog("[%9.3f ms] DOC %d treat id=%-5d sev=%d wait=%.3f ms\n",
                 (start - sh->t0_ns) / 1e6, d, p.id, p.severity, wait / 1e6);

        sleep_us(cfg->treat_ms[s] * 1000L);
        st->busy_ns += now_ns() - start;
    }
    st->sem_ops = g_sem_ops;
}
