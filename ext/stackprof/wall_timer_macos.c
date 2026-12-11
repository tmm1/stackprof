/* Darwin's pthread_kill can deadlock if called from a signal handler that
 * interrupted libpthread. Signal the profiled thread from a worker instead.
 * The kernel timer sets the deadlines, independent of the worker's wakeups. */
#include "wall_timer.h"

#include <sys/event.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>

static int wall_kq = -1;
static pthread_t wall_worker;
static unsigned wall_forks; /* Concurrent native forks can overlap. */
static int wall_stopping;
static int wall_tick_error; /* Read only after joining the worker. */

static void *
wall_tick(void *target)
{
    struct kevent event;
    wall_tick_error = 0;
    while (!__atomic_load_n(&wall_stopping, __ATOMIC_ACQUIRE)) {
	if (kevent(wall_kq, NULL, 0, &event, 1, NULL) < 0) {
	    if (errno == EINTR) continue;
	    wall_tick_error = errno;
	    break;
	}
	if (event.filter == EVFILT_TIMER &&
	    !__atomic_load_n(&wall_stopping, __ATOMIC_ACQUIRE) &&
	    !__atomic_load_n(&wall_forks, __ATOMIC_ACQUIRE)) {
	    int err = pthread_kill(target, SIGALRM);
	    if (err) {
		if (err != ESRCH) wall_tick_error = err;
		break;
	    }
	}
    }
    return NULL;
}

static int
wall_worker_stop(void)
{
    struct kevent wake;
    if (wall_kq < 0) return 0;
    __atomic_store_n(&wall_stopping, 1, __ATOMIC_RELEASE);
    /* If the wake fails, the next periodic tick still wakes the worker. */
    EV_SET(&wake, 1, EVFILT_USER, EV_ADD | EV_ONESHOT, NOTE_TRIGGER, 0, NULL);
    (void)kevent(wall_kq, &wake, 1, NULL, 0, NULL);
    int err = pthread_join(wall_worker, NULL);
    if (err) return err;
    close(wall_kq);
    wall_kq = -1;
    return wall_tick_error;
}

int
stackprof_wall_timer_stop(void)
{
    int err = wall_worker_stop();
    struct sigaction ignore = {0};
    ignore.sa_handler = SIG_IGN;
    ignore.sa_flags = SA_RESTART;
    sigemptyset(&ignore.sa_mask);
    if (sigaction(SIGALRM, &ignore, NULL) < 0 && !err) return errno;
    return err;
}

int
stackprof_wall_timer_start(unsigned usec, void (*sample)(int, siginfo_t *, void *))
{
    struct kevent timer;
    struct sigaction action = {0}, previous;
    sigset_t all, old;
    int err;

    action.sa_sigaction = sample;
    action.sa_flags = SA_RESTART | SA_SIGINFO;
    sigemptyset(&action.sa_mask);

    if (wall_kq >= 0) return EBUSY;
    if ((wall_kq = kqueue()) < 0) return errno;
    EV_SET(&timer, 1, EVFILT_TIMER, EV_ADD, NOTE_USECONDS | NOTE_CRITICAL, usec, NULL);
    if (fcntl(wall_kq, F_SETFD, FD_CLOEXEC) < 0 ||
	kevent(wall_kq, &timer, 1, NULL, 0, NULL) < 0 ||
	sigaction(SIGALRM, &action, &previous) < 0) {
	err = errno;
	goto close_queue;
    }
    __atomic_store_n(&wall_stopping, 0, __ATOMIC_RELEASE);
    sigfillset(&all);
    if (!(err = pthread_sigmask(SIG_SETMASK, &all, &old))) {
	err = pthread_create(&wall_worker, NULL, wall_tick, pthread_self());
	int restore_err = pthread_sigmask(SIG_SETMASK, &old, NULL);
	if (!err) {
	    if (!restore_err) return 0;
	    err = wall_worker_stop();
	    if (sigaction(SIGALRM, &previous, NULL) < 0) return errno;
	    return err ? err : restore_err;
	}
    }
    if (sigaction(SIGALRM, &previous, NULL) < 0) err = errno;
close_queue:
    close(wall_kq);
    wall_kq = -1;
    return err;
}

int
stackprof_wall_timer_should_sample(int sig, pthread_t target)
{
    (void)sig;
    return !__atomic_load_n(&wall_forks, __ATOMIC_ACQUIRE) && pthread_self() == target;
}

void
stackprof_wall_timer_atfork_prepare(int wall_running)
{
    (void)wall_running;
    /* Keep the parent's worker; suppress wall samples until fork returns. */
    __atomic_fetch_add(&wall_forks, 1, __ATOMIC_ACQ_REL);
}

void
stackprof_wall_timer_atfork_parent(int wall_running, unsigned usec)
{
    (void)wall_running;
    (void)usec;
    __atomic_fetch_sub(&wall_forks, 1, __ATOMIC_ACQ_REL);
}

void
stackprof_wall_timer_atfork_child(void)
{
    /* The worker and kqueue are not inherited; the fd number may be reused. */
    wall_kq = -1;
    __atomic_store_n(&wall_forks, 0, __ATOMIC_RELEASE);
}
