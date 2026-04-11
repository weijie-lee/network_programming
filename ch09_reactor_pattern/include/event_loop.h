/**
 * event_loop.h - Single-threaded event loop built on epoll + eventfd
 *
 * The event loop owns an epoll instance and a table of channels indexed by fd.
 * It supports wakeup via eventfd so that other threads can post work to it.
 */

#ifndef MINI_REACTOR_EVENT_LOOP_H
#define MINI_REACTOR_EVENT_LOOP_H

#include <sys/epoll.h>

/* Forward declaration. */
struct channel;

#define MAX_EPOLL_EVENTS 1024
#define DEFAULT_MAX_FD   65536

struct event_loop {
    int              epoll_fd;
    int              running;

    struct channel **channels;      /* indexed by fd */
    int              max_fd;        /* size of the channels array */

    int              event_fd;      /* eventfd for cross-thread wakeup */
    struct channel  *wakeup_channel;

    struct epoll_event active_events[MAX_EPOLL_EVENTS];
};

/* Create a new event loop. Returns NULL on failure. */
struct event_loop *event_loop_create(void);

/* Destroy the event loop and release all resources. */
void event_loop_destroy(struct event_loop *loop);

/* Run the event loop (blocks until event_loop_stop is called). */
void event_loop_run(struct event_loop *loop);

/* Signal the loop to stop after the current iteration. */
void event_loop_stop(struct event_loop *loop);

/**
 * Register or update a channel's interest set in epoll.
 * Automatically performs EPOLL_CTL_ADD the first time and EPOLL_CTL_MOD
 * on subsequent calls.
 */
void event_loop_update_channel(struct event_loop *loop, struct channel *ch);

/* Remove a channel from epoll. */
void event_loop_remove_channel(struct event_loop *loop, struct channel *ch);

/**
 * Write to the internal eventfd to wake up the event loop
 * (useful when another thread wants the loop to process pending work).
 */
void event_loop_wakeup(struct event_loop *loop);

#endif /* MINI_REACTOR_EVENT_LOOP_H */
