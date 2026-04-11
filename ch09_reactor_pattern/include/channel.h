/**
 * channel.h - Event channel: maps an fd to its callbacks and interest set
 *
 * A channel does NOT own the file descriptor; the caller is responsible
 * for closing it. The channel simply tracks which events are of interest
 * and dispatches revents to the appropriate callback.
 */

#ifndef MINI_REACTOR_CHANNEL_H
#define MINI_REACTOR_CHANNEL_H

#include <stdint.h>

/* Forward declaration. */
struct event_loop;
struct channel;

/* Callback signature: receives the channel and the user_data pointer. */
typedef void (*event_callback_fn)(struct channel *ch, void *user_data);

struct channel {
    int                fd;
    uint32_t           events;      /* interest set (EPOLLIN, EPOLLOUT, ...) */
    uint32_t           revents;     /* events returned by epoll_wait */

    event_callback_fn  read_cb;
    event_callback_fn  write_cb;
    event_callback_fn  close_cb;
    event_callback_fn  error_cb;
    void              *user_data;

    struct event_loop *loop;
    int                added_to_loop;  /* whether epoll_ctl ADD has been done */
};

/* Create a channel associated with `loop` and `fd`. Returns NULL on failure. */
struct channel *channel_create(struct event_loop *loop, int fd);

/* Destroy (free) the channel. Does NOT close the fd. */
void channel_destroy(struct channel *ch);

/* Set callback functions. */
void channel_set_read_callback(struct channel *ch, event_callback_fn cb);
void channel_set_write_callback(struct channel *ch, event_callback_fn cb);
void channel_set_close_callback(struct channel *ch, event_callback_fn cb);
void channel_set_error_callback(struct channel *ch, event_callback_fn cb);

/* Modify the interest set and update epoll via the event loop. */
void channel_enable_reading(struct channel *ch);
void channel_enable_writing(struct channel *ch);
void channel_disable_writing(struct channel *ch);
void channel_disable_all(struct channel *ch);

/* Dispatch revents to the matching callbacks. Called by the event loop. */
void channel_handle_event(struct channel *ch);

/* Query helpers. */
int channel_is_writing(const struct channel *ch);

#endif /* MINI_REACTOR_CHANNEL_H */
