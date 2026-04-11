/**
 * channel.c - Event channel implementation
 */

#include "channel.h"
#include "event_loop.h"

#include <stdlib.h>
#include <sys/epoll.h>

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

struct channel *channel_create(struct event_loop *loop, int fd)
{
    struct channel *ch = calloc(1, sizeof(*ch));
    if (!ch)
        return NULL;

    ch->fd            = fd;
    ch->events        = 0;
    ch->revents       = 0;
    ch->read_cb       = NULL;
    ch->write_cb      = NULL;
    ch->close_cb      = NULL;
    ch->error_cb      = NULL;
    ch->user_data     = NULL;
    ch->loop          = loop;
    ch->added_to_loop = 0;
    return ch;
}

void channel_destroy(struct channel *ch)
{
    if (!ch)
        return;
    free(ch);
}

/* ------------------------------------------------------------------ */
/* Callback setters                                                   */
/* ------------------------------------------------------------------ */

void channel_set_read_callback(struct channel *ch, event_callback_fn cb)
{
    ch->read_cb = cb;
}

void channel_set_write_callback(struct channel *ch, event_callback_fn cb)
{
    ch->write_cb = cb;
}

void channel_set_close_callback(struct channel *ch, event_callback_fn cb)
{
    ch->close_cb = cb;
}

void channel_set_error_callback(struct channel *ch, event_callback_fn cb)
{
    ch->error_cb = cb;
}

/* ------------------------------------------------------------------ */
/* Interest-set management                                            */
/* ------------------------------------------------------------------ */

/* Helper: push the current interest set into epoll via the event loop. */
static void channel_update(struct channel *ch)
{
    event_loop_update_channel(ch->loop, ch);
}

void channel_enable_reading(struct channel *ch)
{
    ch->events |= EPOLLIN;
    channel_update(ch);
}

void channel_enable_writing(struct channel *ch)
{
    ch->events |= EPOLLOUT;
    channel_update(ch);
}

void channel_disable_writing(struct channel *ch)
{
    ch->events &= ~(uint32_t)EPOLLOUT;
    channel_update(ch);
}

void channel_disable_all(struct channel *ch)
{
    ch->events = 0;
    event_loop_remove_channel(ch->loop, ch);
    ch->added_to_loop = 0;
}

/* ------------------------------------------------------------------ */
/* Event dispatch                                                     */
/* ------------------------------------------------------------------ */

void channel_handle_event(struct channel *ch)
{
    /* Handle error first. */
    if (ch->revents & (EPOLLERR)) {
        if (ch->error_cb)
            ch->error_cb(ch, ch->user_data);
    }

    /* Peer hung up (and nothing to read). */
    if ((ch->revents & EPOLLHUP) && !(ch->revents & EPOLLIN)) {
        if (ch->close_cb)
            ch->close_cb(ch, ch->user_data);
    }

    /* Readable. */
    if (ch->revents & (EPOLLIN | EPOLLPRI | EPOLLRDHUP)) {
        if (ch->read_cb)
            ch->read_cb(ch, ch->user_data);
    }

    /* Writable. */
    if (ch->revents & EPOLLOUT) {
        if (ch->write_cb)
            ch->write_cb(ch, ch->user_data);
    }
}

/* ------------------------------------------------------------------ */
/* Queries                                                            */
/* ------------------------------------------------------------------ */

int channel_is_writing(const struct channel *ch)
{
    return (ch->events & EPOLLOUT) != 0;
}
