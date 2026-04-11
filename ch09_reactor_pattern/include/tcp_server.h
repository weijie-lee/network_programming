/**
 * tcp_server.h - Single-threaded TCP server built on the mini-reactor
 *
 * Listens on a port, accepts connections, and dispatches events through
 * user-supplied callbacks (on_connection, on_message, on_close).
 */

#ifndef MINI_REACTOR_TCP_SERVER_H
#define MINI_REACTOR_TCP_SERVER_H

#include "tcp_connection.h"

/* Forward declarations. */
struct event_loop;
struct channel;

#define MAX_CONNECTIONS 10240

struct tcp_server {
    struct event_loop       *loop;
    int                      listen_fd;
    struct channel          *listen_channel;

    struct tcp_connection   *connections[MAX_CONNECTIONS]; /* indexed by fd */
    int                      max_connections;

    connection_callback_fn   on_connection;
    connection_callback_fn   on_message;
    connection_callback_fn   on_close;
};

/**
 * Create a tcp_server that will run on `loop` and listen on `port`.
 * Does NOT start listening until tcp_server_start() is called.
 * Returns NULL on failure.
 */
struct tcp_server *tcp_server_create(struct event_loop *loop, int port);

/**
 * Bind, listen, and register the listening socket with the event loop.
 * Returns 0 on success, -1 on failure.
 */
int tcp_server_start(struct tcp_server *server);

/* Stop listening and destroy all connections and resources. */
void tcp_server_destroy(struct tcp_server *server);

/* Set the three application-level callbacks. */
void tcp_server_set_connection_callback(struct tcp_server *server,
                                         connection_callback_fn cb);
void tcp_server_set_message_callback(struct tcp_server *server,
                                      connection_callback_fn cb);
void tcp_server_set_close_callback(struct tcp_server *server,
                                    connection_callback_fn cb);

#endif /* MINI_REACTOR_TCP_SERVER_H */
