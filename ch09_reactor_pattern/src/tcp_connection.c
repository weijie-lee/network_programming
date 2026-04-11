/**
 * tcp_connection.c - TCP connection implementation
 */

#include "tcp_connection.h"
#include "channel.h"
#include "event_loop.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Internal channel callbacks                                         */
/* ------------------------------------------------------------------ */

static void conn_handle_read(struct channel *ch, void *user_data)
{
    struct tcp_connection *conn = (struct tcp_connection *)user_data;

    ssize_t n = buffer_read_fd(&conn->input_buffer, ch->fd);
    if (n > 0) {
        if (conn->on_message)
            conn->on_message(conn, conn->user_data);
    } else if (n == 0) {
        /* Peer closed connection. */
        if (conn->on_close)
            conn->on_close(conn, conn->user_data);
    } else {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            fprintf(stderr, "tcp_connection read error: %s\n", strerror(errno));
            if (conn->on_close)
                conn->on_close(conn, conn->user_data);
        }
    }
}

static void conn_handle_write(struct channel *ch, void *user_data)
{
    struct tcp_connection *conn = (struct tcp_connection *)user_data;

    if (buffer_readable_bytes(&conn->output_buffer) == 0) {
        channel_disable_writing(ch);
        return;
    }

    ssize_t n = buffer_write_fd(&conn->output_buffer, ch->fd);
    if (n < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            fprintf(stderr, "tcp_connection write error: %s\n", strerror(errno));
            channel_disable_writing(ch);
        }
        return;
    }

    /* If all data has been written, disable EPOLLOUT. */
    if (buffer_readable_bytes(&conn->output_buffer) == 0) {
        channel_disable_writing(ch);

        /* If we are in the middle of a graceful shutdown, finish it now. */
        if (conn->state == CONN_DISCONNECTING) {
            shutdown(ch->fd, SHUT_WR);
        }
    }
}

static void conn_handle_close(struct channel *ch, void *user_data)
{
    (void)ch;
    struct tcp_connection *conn = (struct tcp_connection *)user_data;
    if (conn->on_close)
        conn->on_close(conn, conn->user_data);
}

static void conn_handle_error(struct channel *ch, void *user_data)
{
    (void)ch;
    struct tcp_connection *conn = (struct tcp_connection *)user_data;
    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(ch->fd, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err)
        fprintf(stderr, "tcp_connection error on fd %d: %s\n", ch->fd, strerror(err));

    if (conn->on_close)
        conn->on_close(conn, conn->user_data);
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

struct tcp_connection *tcp_connection_create(struct event_loop *loop,
                                             int fd,
                                             const char *peer_addr)
{
    struct tcp_connection *conn = calloc(1, sizeof(*conn));
    if (!conn)
        return NULL;

    conn->loop = loop;
    conn->state = CONN_CONNECTING;

    snprintf(conn->peer_addr, sizeof(conn->peer_addr), "%s", peer_addr);

    if (buffer_init(&conn->input_buffer, BUFFER_INITIAL_CAPACITY) < 0) {
        free(conn);
        return NULL;
    }
    if (buffer_init(&conn->output_buffer, BUFFER_INITIAL_CAPACITY) < 0) {
        buffer_destroy(&conn->input_buffer);
        free(conn);
        return NULL;
    }

    conn->channel = channel_create(loop, fd);
    if (!conn->channel) {
        buffer_destroy(&conn->input_buffer);
        buffer_destroy(&conn->output_buffer);
        free(conn);
        return NULL;
    }

    /* Wire up channel callbacks to our internal handlers. */
    channel_set_read_callback(conn->channel, conn_handle_read);
    channel_set_write_callback(conn->channel, conn_handle_write);
    channel_set_close_callback(conn->channel, conn_handle_close);
    channel_set_error_callback(conn->channel, conn_handle_error);
    conn->channel->user_data = conn;

    return conn;
}

void tcp_connection_destroy(struct tcp_connection *conn)
{
    if (!conn)
        return;

    conn->state = CONN_DISCONNECTED;

    if (conn->channel) {
        channel_disable_all(conn->channel);
        close(conn->channel->fd);
        channel_destroy(conn->channel);
    }

    buffer_destroy(&conn->input_buffer);
    buffer_destroy(&conn->output_buffer);
    free(conn);
}

/* ------------------------------------------------------------------ */
/* Establish                                                          */
/* ------------------------------------------------------------------ */

void tcp_connection_established(struct tcp_connection *conn)
{
    conn->state = CONN_CONNECTED;
    channel_enable_reading(conn->channel);

    if (conn->on_connection)
        conn->on_connection(conn, conn->user_data);
}

/* ------------------------------------------------------------------ */
/* Send                                                               */
/* ------------------------------------------------------------------ */

int tcp_connection_send(struct tcp_connection *conn, const char *data, size_t len)
{
    if (conn->state != CONN_CONNECTED)
        return -1;

    ssize_t nwrote = 0;

    /*
     * Optimization: if the output buffer is empty, try writing directly.
     * This avoids copying into the buffer and an extra epoll round-trip
     * for small, infrequent messages.
     */
    if (buffer_readable_bytes(&conn->output_buffer) == 0) {
        nwrote = write(conn->channel->fd, data, len);
        if (nwrote < 0) {
            nwrote = 0;
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                fprintf(stderr, "tcp_connection_send write error: %s\n",
                        strerror(errno));
                return -1;
            }
        }
    }

    /* If there is remaining data, buffer it and enable EPOLLOUT. */
    size_t remaining = len - (size_t)nwrote;
    if (remaining > 0) {
        if (buffer_append(&conn->output_buffer, data + nwrote, remaining) < 0)
            return -1;
        if (!channel_is_writing(conn->channel))
            channel_enable_writing(conn->channel);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Graceful shutdown                                                  */
/* ------------------------------------------------------------------ */

void tcp_connection_shutdown(struct tcp_connection *conn)
{
    if (conn->state != CONN_CONNECTED)
        return;

    conn->state = CONN_DISCONNECTING;

    if (buffer_readable_bytes(&conn->output_buffer) == 0) {
        /* Nothing pending — shut down the write side now. */
        shutdown(conn->channel->fd, SHUT_WR);
    }
    /* Otherwise the write callback will call shutdown after draining. */
}
