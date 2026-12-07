#ifndef QTL_PLATFORM_H
#define QTL_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

/* Operations returning int return zero on success or a positive errno value.
 * Create/init transfers one handle to the caller on success. Destroy after
 * all users have stopped. A successful join also releases the thread handle. */
typedef struct plat_timer plat_timer_t;
typedef struct plat_ipc plat_ipc_t;
typedef struct plat_mutex plat_mutex_t;
typedef struct plat_thread plat_thread_t;

typedef struct {
    const char *os, *arch, *version, *preempt_rt; /* process-lifetime strings */
    uint64_t clock_hz; /* frequency of plat_cycles(), including emulated ticks */
} plat_info_t;

int plat_info(plat_info_t *out);
uint64_t plat_now_ns(void); /* monotonic, common time base across threads */
uint64_t plat_cycles(void);
int plat_set_rt_priority(int priority); /* calling thread, FIFO */
int plat_pin_current(unsigned cpu); /* common CPU for inversion participants */
int plat_first_allowed_cpu(unsigned *cpu);
int plat_thread_create(plat_thread_t **out, void *(*entry)(void *), void *arg);
/* Start a load worker below the lowest measurement participant. */
int plat_background_thread_create(plat_thread_t **out, void *(*entry)(void *),
                                  void *arg, int below_priority);
int plat_thread_join(plat_thread_t *thread);

/* Absolute first deadline on the plat_now_ns clock. Each wait returns the
 * oldest outstanding deadline and number of expirations consumed (>=1). */
int plat_periodic_timer_create(plat_timer_t **out, uint64_t first_ns,
                               uint64_t period_ns);
int plat_periodic_timer_wait(plat_timer_t *timer, uint64_t *deadline_ns,
                             uint64_t *expirations);
void plat_periodic_timer_destroy(plat_timer_t *timer);

/* One client, one server per endpoint. Fixed-size token echoed on reply.
 * Server calls receive then reply on the same thread. Shutdown wakes blocked
 * senders/receivers and causes outstanding or future operations to fail. */
int plat_ipc_create(plat_ipc_t **out);
int plat_ipc_roundtrip(plat_ipc_t *ipc, uint32_t token, uint32_t *echo);
int plat_ipc_receive(plat_ipc_t *ipc, uint32_t *token);
int plat_ipc_reply(plat_ipc_t *ipc, uint32_t token);
int plat_ipc_shutdown(plat_ipc_t *ipc);
void plat_ipc_destroy(plat_ipc_t *ipc);

int plat_mutex_init(plat_mutex_t **out, bool prio_inherit);
int plat_mutex_lock(plat_mutex_t *mutex);
int plat_mutex_unlock(plat_mutex_t *mutex);
void plat_mutex_destroy(plat_mutex_t *mutex);

#endif
