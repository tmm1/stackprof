#ifndef STACKPROF_WALL_TIMER_H
#define STACKPROF_WALL_TIMER_H

#include <pthread.h>
#include <signal.h>

/* Wall-clock timer backend interface (selected in extconf.rb):
 *   start / stop                     - arm and disarm SIGALRM sampling
 *   should_sample                    - filter or forward off-target SIGALRM
 *   atfork_{prepare,parent,child}    - coordinate sampling across fork(2)
 */
int stackprof_wall_timer_start(unsigned usec, void (*sample)(int, siginfo_t *, void *));
int stackprof_wall_timer_stop(void);
int stackprof_wall_timer_should_sample(int sig, pthread_t target);
void stackprof_wall_timer_atfork_prepare(int wall_running);
void stackprof_wall_timer_atfork_parent(int wall_running, unsigned usec);
void stackprof_wall_timer_atfork_child(void);

#endif
