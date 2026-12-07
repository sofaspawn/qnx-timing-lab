#include "platform.h"

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <sys/utsname.h>
#include <time.h>

#define NS_PER_SEC UINT64_C(1000000000)

struct plat_channel {
    int chid;
    int coid;
};

struct plat_timer {
    struct plat_channel channel;
    timer_t id;
    uint64_t next_ns;
    uint64_t period_ns;
};

struct plat_ipc {
    struct plat_channel channel;
    rcvid_t pending; /* owned by the single server thread */
    atomic_bool closed;
};

struct plat_mutex { pthread_mutex_t native; };
struct plat_thread { pthread_t tid; };

static pthread_once_t info_once = PTHREAD_ONCE_INIT;
static struct utsname system_name;
static plat_info_t info;
static int info_error;

static void read_info(void)
{
    struct _clockperiod tick;
    if (uname(&system_name) < 0 || ClockPeriod(CLOCK_MONOTONIC, NULL, &tick, 0) < 0) {
        info_error = errno;
        return;
    }
    fprintf(stderr, "QNX monotonic clock tick: %" PRIu32 " ns\n", tick.nsec);
    info = (plat_info_t){
        .os = "qnx", .arch = system_name.machine, .version = system_name.release,
        .preempt_rt = "na", .clock_hz = SYSPAGE_ENTRY(qtime)->cycles_per_sec
    };
    if (!info.clock_hz) info_error = EIO;
}

int plat_info(plat_info_t *out)
{
    if (!out) return EINVAL;
    int err = pthread_once(&info_once, read_info);
    if (err) return err;
    if (info_error) return info_error;
    *out = info;
    return 0;
}

uint64_t plat_now_ns(void)
{
    return clock_gettime_mon_ns();
}

uint64_t plat_cycles(void)
{
    return ClockCycles();
}

int plat_set_rt_priority(int priority)
{
    struct sched_param param = { .sched_priority = priority };
    int err = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
    if (err) return err;
    int policy;
    err = pthread_getschedparam(pthread_self(), &policy, &param);
    if (err) return err;
    return policy == SCHED_FIFO && param.sched_priority == priority ? 0 : EPERM;
}

int plat_first_allowed_cpu(unsigned *cpu)
{
    if (!cpu) return EINVAL;
    uint64_t mask = 0;
    if (ThreadCtl(_NTO_TCTL_RUNMASK_GET_AND_SET_64, &mask) < 0) return errno;
    for (unsigned i = 0; i < 64; ++i) {
        if (mask & (UINT64_C(1) << i)) {
            *cpu = i;
            return 0;
        }
    }
    return ENODEV;
}

int plat_pin_current(unsigned cpu)
{
    if (cpu >= 64) return EINVAL;
    uint64_t mask = UINT64_C(1) << cpu;
    return ThreadCtl(_NTO_TCTL_RUNMASK_GET_AND_SET_64, &mask) < 0 ? errno : 0;
}

static int create_thread(plat_thread_t **out, void *(*entry)(void *), void *arg,
                         const pthread_attr_t *attr)
{
    if (!out || !entry) return EINVAL;
    plat_thread_t *thread = malloc(sizeof(*thread));
    if (!thread) return ENOMEM;
    int err = pthread_create(&thread->tid, attr, entry, arg);
    if (err) free(thread);
    else *out = thread;
    return err;
}

int plat_thread_create(plat_thread_t **out, void *(*entry)(void *), void *arg)
{
    return create_thread(out, entry, arg, NULL);
}

int plat_background_thread_create(plat_thread_t **out, void *(*entry)(void *),
                                  void *arg, int below_priority)
{
    int lowest = sched_get_priority_min(SCHED_RR);
    if (lowest < 0) return errno;
    if (lowest >= below_priority) return ENOTSUP;
    struct sched_param param = { .sched_priority = lowest };
    pthread_attr_t attr;
    int err = pthread_attr_init(&attr);
    if (err) return err;
    err = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    if (!err) err = pthread_attr_setschedpolicy(&attr, SCHED_RR);
    if (!err) err = pthread_attr_setschedparam(&attr, &param);
    if (!err) err = create_thread(out, entry, arg, &attr);
    pthread_attr_destroy(&attr);
    return err;
}

int plat_thread_join(plat_thread_t *thread)
{
    if (!thread) return EINVAL;
    int err = pthread_join(thread->tid, NULL);
    if (!err) free(thread);
    return err;
}

static int open_channel(struct plat_channel *channel)
{
    channel->chid = ChannelCreate(_NTO_CHF_PRIVATE);
    if (channel->chid < 0) return errno;
    channel->coid = ConnectAttach(0, 0, channel->chid, _NTO_SIDE_CHANNEL, 0);
    if (channel->coid < 0) {
        int err = errno;
        ChannelDestroy(channel->chid);
        return err;
    }
    return 0;
}

static int arm_deadline(plat_timer_t *timer)
{
    struct itimerspec when = {
        .it_value = { .tv_sec = (time_t)(timer->next_ns / NS_PER_SEC),
                      .tv_nsec = (long)(timer->next_ns % NS_PER_SEC) }
    };
    return timer_settime(timer->id, TIMER_ABSTIME, &when, NULL) < 0 ? errno : 0;
}

int plat_periodic_timer_create(plat_timer_t **out, uint64_t first_ns, uint64_t period_ns)
{
    if (!out || !first_ns || !period_ns) return EINVAL;
    int policy;
    struct sched_param param;
    int err = pthread_getschedparam(pthread_self(), &policy, &param);
    if (err) return err;
    plat_timer_t *timer = malloc(sizeof(*timer));
    if (!timer) return ENOMEM;
    timer->next_ns = first_ns;
    timer->period_ns = period_ns;
    err = open_channel(&timer->channel);
    if (err) {
        free(timer);
        return err;
    }
    struct sigevent event;
    SIGEV_PULSE_INIT(&event, timer->channel.coid, param.sched_priority,
                     _PULSE_CODE_MINAVAIL, 0);
    if (timer_create(CLOCK_MONOTONIC, &event, &timer->id) < 0) {
        err = errno;
        ConnectDetach(timer->channel.coid);
        ChannelDestroy(timer->channel.chid);
        free(timer);
        return err;
    }
    *out = timer;
    return 0;
}

int plat_periodic_timer_wait(plat_timer_t *timer, uint64_t *deadline_ns, uint64_t *expirations)
{
    if (!timer || !deadline_ns || !expirations) return EINVAL;
    /* One absolute pulse per wait avoids stale queued pulses after an overrun.
     * Advance only by whole periods on the original deadline grid. */
    int err = arm_deadline(timer);
    if (err) return err;
    struct _pulse pulse;
    while (MsgReceivePulse(timer->channel.chid, &pulse, sizeof(pulse), NULL) < 0) {
        if (errno != EINTR) return errno;
    }
    if (pulse.code != _PULSE_CODE_MINAVAIL) return EPROTO;
    uint64_t now = plat_now_ns();
    if (now < timer->next_ns) return EIO;
    uint64_t count = 1 + (now - timer->next_ns) / timer->period_ns;
    if (count > (UINT64_MAX - timer->next_ns) / timer->period_ns) return EOVERFLOW;
    *deadline_ns = timer->next_ns;
    *expirations = count;
    timer->next_ns += count * timer->period_ns;
    return 0;
}

void plat_periodic_timer_destroy(plat_timer_t *timer)
{
    if (!timer) return;
    timer_delete(timer->id);
    ConnectDetach(timer->channel.coid);
    ChannelDestroy(timer->channel.chid);
    free(timer);
}

int plat_ipc_create(plat_ipc_t **out)
{
    if (!out) return EINVAL;
    plat_ipc_t *ipc = calloc(1, sizeof(*ipc));
    if (!ipc) return ENOMEM;
    atomic_init(&ipc->closed, false);
    int err = open_channel(&ipc->channel);
    if (err) free(ipc);
    else *out = ipc;
    return err;
}

int plat_ipc_roundtrip(plat_ipc_t *ipc, uint32_t token, uint32_t *echo)
{
    if (!ipc || !echo) return EINVAL;
    if (atomic_load(&ipc->closed)) return ECANCELED;
    return MsgSend(ipc->channel.coid, &token, sizeof(token), echo, sizeof(*echo)) < 0
               ? errno : 0;
}

int plat_ipc_receive(plat_ipc_t *ipc, uint32_t *token)
{
    if (!ipc || !token) return EINVAL;
    if (ipc->pending) return EBUSY;
    union { struct _pulse pulse; uint32_t token; } msg;
    for (;;) {
        if (atomic_load(&ipc->closed)) return ECANCELED;
        rcvid_t id = MsgReceive(ipc->channel.chid, &msg, sizeof(msg), NULL);
        if (id < 0) {
            if (errno == EINTR) continue;
            return errno;
        }
        if (id > 0) {
            ipc->pending = id;
            *token = msg.token;
            return 0;
        }
    }
}

int plat_ipc_reply(plat_ipc_t *ipc, uint32_t token)
{
    if (!ipc) return EINVAL;
    if (atomic_load(&ipc->closed)) return ECANCELED;
    if (!ipc->pending) return EINVAL;
    rcvid_t id = ipc->pending;
    ipc->pending = 0;
    return MsgReply(id, 0, &token, sizeof(token)) < 0 ? errno : 0;
}

int plat_ipc_shutdown(plat_ipc_t *ipc)
{
    if (!ipc) return EINVAL;
    if (atomic_exchange(&ipc->closed, true)) return 0;
    return ChannelDestroy(ipc->channel.chid) < 0 ? errno : 0;
}

void plat_ipc_destroy(plat_ipc_t *ipc)
{
    if (!ipc) return;
    plat_ipc_shutdown(ipc);
    ConnectDetach(ipc->channel.coid);
    free(ipc);
}

int plat_mutex_init(plat_mutex_t **out, bool prio_inherit)
{
    if (!out) return EINVAL;
    plat_mutex_t *mutex = malloc(sizeof(*mutex));
    if (!mutex) return ENOMEM;
    pthread_mutexattr_t attr;
    int err = pthread_mutexattr_init(&attr);
    if (!err) {
        err = pthread_mutexattr_setprotocol(&attr, prio_inherit ? PTHREAD_PRIO_INHERIT
                                                              : PTHREAD_PRIO_NONE);
        if (!err) err = pthread_mutex_init(&mutex->native, &attr);
        pthread_mutexattr_destroy(&attr);
    }
    if (err) free(mutex);
    else *out = mutex;
    return err;
}

int plat_mutex_lock(plat_mutex_t *mutex)
{
    return mutex ? pthread_mutex_lock(&mutex->native) : EINVAL;
}

int plat_mutex_unlock(plat_mutex_t *mutex)
{
    return mutex ? pthread_mutex_unlock(&mutex->native) : EINVAL;
}

void plat_mutex_destroy(plat_mutex_t *mutex)
{
    if (!mutex) return;
    pthread_mutex_destroy(&mutex->native);
    free(mutex);
}
