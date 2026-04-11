/**
 * event_loop.c - Single-threaded event loop implementation
 */

#include "event_loop.h"
#include "channel.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Internal: wakeup channel callback                                  */
/* ------------------------------------------------------------------ */

static void handle_wakeup(struct channel *ch, void *user_data)
{
    (void)user_data;
    uint64_t val;
    /* Drain the eventfd so it doesn't keep firing. */
    ssize_t n = read(ch->fd, &val, sizeof(val));
    (void)n;
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

struct event_loop *event_loop_create(void)
{
    struct event_loop *loop = calloc(1, sizeof(*loop));
    if (!loop)
        return NULL;

    loop->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (loop->epoll_fd < 0) {
        perror("epoll_create1");
        free(loop);
        return NULL;
    }

    /* Allocate channel pointer table. */
    loop->max_fd   = DEFAULT_MAX_FD;
    loop->channels = calloc((size_t)loop->max_fd, sizeof(struct channel *));
    if (!loop->channels) {
        close(loop->epoll_fd);
        free(loop);
        return NULL;
    }

    /* Create eventfd for cross-thread wakeup. */
    loop->event_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (loop->event_fd < 0) {
        perror("eventfd");
        free(loop->channels);
        close(loop->epoll_fd);
        free(loop);
        return NULL;
    }

    /* Wrap the eventfd in a channel so epoll can monitor it. */
    loop->wakeup_channel = channel_create(loop, loop->event_fd);
    if (!loop->wakeup_channel) {
        close(loop->event_fd);
        free(loop->channels);
        close(loop->epoll_fd);
        free(loop);
        return NULL;
    }
    channel_set_read_callback(loop->wakeup_channel, handle_wakeup);
    channel_enable_reading(loop->wakeup_channel);

    loop->running = 0;
    return loop;
}

void event_loop_destroy(struct event_loop *loop)
{
    if (!loop)
        return;

    channel_disable_all(loop->wakeup_channel);
    channel_destroy(loop->wakeup_channel);
    close(loop->event_fd);
    close(loop->epoll_fd);
    free(loop->channels);
    free(loop);
}

/* ------------------------------------------------------------------ */
/* Grow the channel table if fd exceeds current capacity.             */
/* ------------------------------------------------------------------ */

static int ensure_channel_slot(struct event_loop *loop, int fd)
{
    if (fd < loop->max_fd)
        return 0;

    int new_max = loop->max_fd;
    while (new_max <= fd)
        new_max *= 2;

    struct channel **new_arr = realloc(loop->channels,
                                       (size_t)new_max * sizeof(struct channel *));
    if (!new_arr)
        return -1;

    /* Zero-initialise new slots. */
    memset(new_arr + loop->max_fd, 0,
           (size_t)(new_max - loop->max_fd) * sizeof(struct channel *));
    loop->channels = new_arr;
    loop->max_fd   = new_max;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Channel management                                                 */
/* ------------------------------------------------------------------ */

void event_loop_update_channel(struct event_loop *loop, struct channel *ch)
{
    int fd = ch->fd;

    if (ensure_channel_slot(loop, fd) < 0) {
        fprintf(stderr, "event_loop: failed to grow channel table\n");
        return;
    }

    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events  = ch->events;
    ev.data.fd = fd;

    if (!ch->added_to_loop) {
        /* First time: ADD. */
        if (epoll_ctl(loop->epoll_fd, EPOLL_CTL_ADD, fd, &ev) < 0) {
            perror("epoll_ctl ADD");
            return;
        }
        ch->added_to_loop = 1;
        loop->channels[fd] = ch;
    } else {
        /* Already registered: MOD. */
        if (epoll_ctl(loop->epoll_fd, EPOLL_CTL_MOD, fd, &ev) < 0) {
            perror("epoll_ctl MOD");
            return;
        }
    }
}

void event_loop_remove_channel(struct event_loop *loop, struct channel *ch)
{
    int fd = ch->fd;

    if (fd < 0 || fd >= loop->max_fd)
        return;

    if (ch->added_to_loop) {
        epoll_ctl(loop->epoll_fd, EPOLL_CTL_DEL, fd, NULL);
        ch->added_to_loop = 0;
    }
    loop->channels[fd] = NULL;
}

/* ------------------------------------------------------------------ */
/* Main loop                                                          */
/* ------------------------------------------------------------------ */

void event_loop_run(struct event_loop *loop)
{
    loop->running = 1;

    while (loop->running) {
        int n = epoll_wait(loop->epoll_fd, loop->active_events,
                           MAX_EPOLL_EVENTS, 10000 /* 10 s timeout */);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < n; i++) {
            int fd = loop->active_events[i].data.fd;
            if (fd < 0 || fd >= loop->max_fd || !loop->channels[fd])
                continue;

            struct channel *ch = loop->channels[fd];
            ch->revents = loop->active_events[i].events;
            channel_handle_event(ch);
        }
    }
}

void event_loop_stop(struct event_loop *loop)
{
    loop->running = 0;
    event_loop_wakeup(loop);  /* make epoll_wait return immediately */
}

/* ------------------------------------------------------------------ */
/* Wakeup                                                             */
/* ------------------------------------------------------------------ */

void event_loop_wakeup(struct event_loop *loop)
{
    uint64_t val = 1;
    ssize_t n = write(loop->event_fd, &val, sizeof(val));
    if (n != sizeof(val))
        perror("event_loop_wakeup write");
}
