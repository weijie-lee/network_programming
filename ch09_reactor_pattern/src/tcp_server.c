/**
 * tcp_server.c - TCP server implementation
 */

#include "tcp_server.h"
#include "channel.h"
#include "event_loop.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0)
        return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static void format_peer_addr(struct sockaddr_in *addr, char *buf, size_t len)
{
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip));
    snprintf(buf, len, "%s:%d", ip, ntohs(addr->sin_port));
}

/* ------------------------------------------------------------------ */
/* Connection close handler (shared by all connections in this server) */
/* ------------------------------------------------------------------ */

static void server_handle_close(struct tcp_connection *conn, void *user_data)
{
    struct tcp_server *server = (struct tcp_server *)user_data;
    int fd = conn->channel->fd;

    printf("[server] connection closed: %s (fd=%d)\n", conn->peer_addr, fd);

    if (server->on_close)
        server->on_close(conn, server);

    /* Remove from tracking table and destroy. */
    if (fd >= 0 && fd < server->max_connections)
        server->connections[fd] = NULL;

    tcp_connection_destroy(conn);
}

/* ------------------------------------------------------------------ */
/* Accept callback                                                    */
/* ------------------------------------------------------------------ */

static void handle_accept(struct channel *ch, void *user_data)
{
    struct tcp_server *server = (struct tcp_server *)user_data;
    struct sockaddr_in peer_addr;
    socklen_t addr_len = sizeof(peer_addr);

    /* Accept in a loop: edge-triggered epoll may batch multiple connections. */
    while (1) {
        int conn_fd = accept4(ch->fd, (struct sockaddr *)&peer_addr,
                              &addr_len, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (conn_fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;  /* all pending connections accepted */
            perror("accept4");
            break;
        }

        if (conn_fd >= server->max_connections) {
            fprintf(stderr, "tcp_server: fd %d exceeds max_connections\n", conn_fd);
            close(conn_fd);
            continue;
        }

        char addr_str[64];
        format_peer_addr(&peer_addr, addr_str, sizeof(addr_str));
        printf("[server] new connection: %s (fd=%d)\n", addr_str, conn_fd);

        struct tcp_connection *conn =
            tcp_connection_create(server->loop, conn_fd, addr_str);
        if (!conn) {
            fprintf(stderr, "tcp_server: failed to create tcp_connection\n");
            close(conn_fd);
            continue;
        }

        /* Wire user callbacks. Use the server pointer as user_data
         * for the close handler so it can clean up the tracking table. */
        conn->on_connection = server->on_connection;
        conn->on_message    = server->on_message;
        conn->on_close      = server_handle_close;
        conn->user_data     = server;

        server->connections[conn_fd] = conn;
        tcp_connection_established(conn);
    }
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

struct tcp_server *tcp_server_create(struct event_loop *loop, int port)
{
    struct tcp_server *server = calloc(1, sizeof(*server));
    if (!server)
        return NULL;

    server->loop            = loop;
    server->max_connections = MAX_CONNECTIONS;
    server->listen_fd       = -1;

    /* Create listening socket. */
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        perror("socket");
        free(server);
        return NULL;
    }

    /* Allow port reuse. */
    int optval = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        free(server);
        return NULL;
    }

    server->listen_fd = fd;
    return server;
}

int tcp_server_start(struct tcp_server *server)
{
    if (listen(server->listen_fd, SOMAXCONN) < 0) {
        perror("listen");
        return -1;
    }

    /* Create a channel for the listening socket. */
    server->listen_channel = channel_create(server->loop, server->listen_fd);
    if (!server->listen_channel)
        return -1;

    channel_set_read_callback(server->listen_channel, handle_accept);
    server->listen_channel->user_data = server;
    channel_enable_reading(server->listen_channel);

    printf("[server] listening on port (fd=%d)\n", server->listen_fd);
    return 0;
}

void tcp_server_destroy(struct tcp_server *server)
{
    if (!server)
        return;

    /* Close all active connections. */
    for (int i = 0; i < server->max_connections; i++) {
        if (server->connections[i]) {
            tcp_connection_destroy(server->connections[i]);
            server->connections[i] = NULL;
        }
    }

    /* Remove and close listen channel. */
    if (server->listen_channel) {
        channel_disable_all(server->listen_channel);
        channel_destroy(server->listen_channel);
    }
    if (server->listen_fd >= 0)
        close(server->listen_fd);

    free(server);
}

/* ------------------------------------------------------------------ */
/* Callback setters                                                   */
/* ------------------------------------------------------------------ */

void tcp_server_set_connection_callback(struct tcp_server *server,
                                         connection_callback_fn cb)
{
    server->on_connection = cb;
}

void tcp_server_set_message_callback(struct tcp_server *server,
                                      connection_callback_fn cb)
{
    server->on_message = cb;
}

void tcp_server_set_close_callback(struct tcp_server *server,
                                    connection_callback_fn cb)
{
    server->on_close = cb;
}
