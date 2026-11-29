#ifndef COMMON_H
#define COMMON_H

#include <limits.h>
#include <semaphore.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "monitor.h"

#define GROUP_ID          1
#define SHM_PREFIX        "/cse325_g1_er_"
#define MAX_BEDS          256
#define MAX_AMBULANCES    32
#define MAX_DOCTORS       32
#define NSEV              3
#define SECONDS_MODE_CAP  50000
#define PILL_ID           (-1)
#define EMPTY_ID          0

#define NOSYNC_RETRIES    20
#define NOSYNC_POLL_US    100
#define NOSYNC_IDLE_EXIT  5

typedef enum {
    MODE_NOSYNC = 0,
    MODE_SEM_FIFO,
    MODE_SEM,
    MODE_MONITOR
} sync_mode_t;

typedef struct {
    sync_mode_t mode;
    int    ambulances;
    int    doctors;
    int    beds;
    int    patients_per_amb;
    long   items;
    double seconds;
    int    mix[NSEV];
    int    gap_ms;
    int    treat_ms[NSEV];
    long   aging_ms;
    unsigned seed;
    int    verbose;
    int    run;
    char   experiment[32];
    char   param_name[32];
    char   param_value[32];
    char   csv_path[256];
    char   log_path[256];
    int    quota[MAX_AMBULANCES];
    int    id_stride;
} config_t;

typedef struct {
    int       id;
    int       severity;
    int       ambulance;
    int       qseq;
    long long arrival_ns;
} patient_t;

typedef struct {
    long cap;
    long prio;
    long fifo;
    long invalid;
    long promoted;
} wa_counters_t;

typedef struct {
    long          generated[NSEV];
    long long     blocked_ns;
    long          sem_ops;
    wa_counters_t c;
} amb_stats_t;

typedef struct {
    long          treated[NSEV];
    long long     wait_sum_ns[NSEV];
    long long     wait_max_ns[NSEV];
    long long     busy_ns;
    long          sem_ops;
    long          pills;
    wa_counters_t c;
} doc_stats_t;

typedef struct {
    config_t  cfg;

    sem_t     empty;
    sem_t     full;
    sem_t     mutex;

    monitor_t mon;
    cond_t    not_full;
    cond_t    not_empty;

    patient_t q[NSEV][MAX_BEDS];
    int       head[NSEV];
    int       tail[NSEV];
    int       cnt[NSEV];
    int       waiting;
    int       next_qseq;
    int       last_qseq[NSEV];

    volatile int producers_done;
    long long t0_ns;

    amb_stats_t amb[MAX_AMBULANCES];
    doc_stats_t doc[MAX_DOCTORS];
    long        coord_sem_ops;

    size_t    ntrack;
    uint8_t   seen[];
} er_shared_t;

enum { EV_ADMIT = 1, EV_TREAT = 2 };

typedef struct {
    int       type;
    int       id;
    int       severity;
    int       ambulance;
    int       doctor;
    int       waiting;
    long long t_ns;
    long long wait_ns;
} log_event_t;

_Static_assert(sizeof(log_event_t) <= PIPE_BUF, "log record too big");

extern long g_sem_ops;
extern volatile sig_atomic_t g_stop;
extern void (*g_on_stop)(void);
void sem_P(sem_t *s);
void sem_V(sem_t *s);
er_shared_t *ipc_create(const config_t *cfg, char *name, size_t namelen,
                        size_t *size_out);
void ipc_destroy(er_shared_t *sh, const char *name, size_t size);
void die(const char *what);

void wa_admit(er_shared_t *sh, const patient_t *p, wa_counters_t *c,
              int *waiting_after);
int  wa_next(er_shared_t *sh, patient_t *out, long long *start_ns,
             wa_counters_t *c);

void ambulance_main(er_shared_t *sh, int a, int logfd);
void doctor_main(er_shared_t *sh, int d, int logfd);
void logger_main(int readfd, const char *path);

long long now_ns(void);
void sleep_us(long us);
void vlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void send_event(int fd, const log_event_t *ev);
const char *mode_name(sync_mode_t m);
int  report_results(er_shared_t *sh, double elapsed_s);

#endif
