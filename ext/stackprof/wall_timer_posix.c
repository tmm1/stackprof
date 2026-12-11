/* Drive wall-clock sampling with ITIMER_REAL and SIGALRM, forwarding off-target
 * signals to the profiled thread. According to POSIX.1-2008 TC1, pthread_kill
 * and pthread_self are async-signal-safe. */
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include "wall_timer.h"

#include <errno.h>
#include <string.h>
#include <sys/time.h>

int
stackprof_wall_timer_start(unsigned usec, void (*sample)(int, siginfo_t *, void *))
{
    struct sigaction sa, previous;
    struct itimerval timer;

    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = sample;
    sa.sa_flags = SA_RESTART | SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGALRM, &sa, &previous) < 0) return errno;

    timer.it_interval.tv_sec = 0;
    timer.it_interval.tv_usec = usec;
    timer.it_value = timer.it_interval;
    if (setitimer(ITIMER_REAL, &timer, NULL) < 0) {
	int err = errno;
	(void)sigaction(SIGALRM, &previous, NULL);
	return err;
    }
    return 0;
}

int
stackprof_wall_timer_stop(void)
{
    struct itimerval timer;
    struct sigaction sa;
    int err = 0;

    memset(&timer, 0, sizeof(timer));
    if (setitimer(ITIMER_REAL, &timer, NULL) < 0) err = errno;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_IGN;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGALRM, &sa, NULL) < 0 && !err) err = errno;
    return err;
}

int
stackprof_wall_timer_should_sample(int sig, pthread_t target)
{
    /* In wall mode, SIGALRM arrives at an arbitrary thread. Forward it to the
     * thread StackProf was started from for useful results under threaded
     * servers. */
    if (pthread_self() != target) {
	pthread_kill(target, sig);
	return 0;
    }
    return 1;
}

void
stackprof_wall_timer_atfork_prepare(int wall_running)
{
    struct itimerval timer;
    if (!wall_running) return;
    memset(&timer, 0, sizeof(timer));
    setitimer(ITIMER_REAL, &timer, NULL);
}

void
stackprof_wall_timer_atfork_parent(int wall_running, unsigned usec)
{
    struct itimerval timer;
    if (!wall_running) return;
    timer.it_interval.tv_sec = 0;
    timer.it_interval.tv_usec = usec;
    timer.it_value = timer.it_interval;
    setitimer(ITIMER_REAL, &timer, NULL);
}

void
stackprof_wall_timer_atfork_child(void)
{
}
