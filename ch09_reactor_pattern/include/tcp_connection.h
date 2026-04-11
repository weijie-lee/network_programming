/**
 * tcp_connection.h - Represents one established TCP connection
 *
 * Manages per-connection input/output buffers and lifecycle states.
 * The connection is always bound to exactly one event loop thread.
 */

#ifndef MINI_REACTOR_TCP_CONNECTION_H
#define MINI_REACTOR_TCP_CONNECTION_H

#include "buffer.h"

/* Forward declarations. */
struct event_loop;
struct channel;
struct tcp_connection;

/* Connection states. */
enum conn_state {
    CONN_CONNECTING    = 0,
    CONN_CONNECTED     = 1,
    CONN_DISCONNECTING = 2,
    CONN_DISCONNECTED  = 3
};

/* Callback types. */
typedef void (*connection_callback_fn)(struct tcp_connection *conn, void *user_data);

struct tcp_connection {
    struct channel       *channel;
    struct buffer         input_buffer;
    struct buffer         output_buffer;
    char                  peer_addr[64];

    connection_callback_fn on_connection;
    connection_callback_fn on_message;
    connection_callback_fn on_close;
    void                  *user_data;

    enum conn_state        state;
    struct event_loop     *loop;
};

/**
 * Create a tcp_connection for an already-accepted fd.
 * `peer_addr` is a human-readable string like "1.2.3.4:5678".
 * Returns NULL on failure.
 */
struct tcp_connection *tcp_connection_create(struct event_loop *loop,
                                             int fd,
                                             const char *peer_addr);

/* Destroy the connection: close fd, free buffers and channel. */
void tcp_connection_destroy(struct tcp_connection *conn);

/**
 * Send data to the peer.
 * If the output buffer is empty and the kernel can accept all data, it is
 * written directly.  Otherwise data is appended to output_buffer and
 * EPOLLOUT is enabled so the write callback drains it later.
 */
int tcp_connection_send(struct tcp_connection *conn, const char *data, size_t len);

/**
 * Initiate a graceful shutdown (half-close).
 * If the output buffer is empty, shutdown(SHUT_WR) is called immediately.
 * Otherwise it is deferred until the write callback finishes draining.
 */
void tcp_connection_shutdown(struct tcp_connection *conn);

/**
 * Called once the connection is fully established to register callbacks
 * and start reading.  Invoked by tcp_server after accept.
 */
void tcp_connection_established(struct tcp_connection *conn);

#endif /* MINI_REACTOR_TCP_CONNECTION_H */
