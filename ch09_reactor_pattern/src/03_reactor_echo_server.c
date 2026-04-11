/**
 * 03_reactor_echo_server.c - Echo server using the mini-reactor library
 *
 * Demonstrates the library in action with minimal application code:
 *   - Create event loop and tcp_server
 *   - Set on_message callback to echo received data back
 *   - Handle SIGINT for graceful shutdown
 *
 * Usage: ./03_reactor_echo_server [port]
 *        Default port: 9000
 */

#include "mini_reactor.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct event_loop *g_loop = NULL;

/* Signal handler: stop the event loop on SIGINT / SIGTERM. */
static void signal_handler(int sig)
{
    (void)sig;
    printf("\n[echo] caught signal, stopping...\n");
    if (g_loop)
        event_loop_stop(g_loop);
}

/* Called when a new connection is fully established. */
static void on_connection(struct tcp_connection *conn, void *user_data)
{
    (void)user_data;
    printf("[echo] client connected: %s\n", conn->peer_addr);
}

/* Called when data arrives on a connection — echo it back. */
static void on_message(struct tcp_connection *conn, void *user_data)
{
    (void)user_data;

    size_t readable = buffer_readable_bytes(&conn->input_buffer);
    if (readable == 0)
        return;

    /* Echo: send exactly what we received. */
    char *data = buffer_read_ptr(&conn->input_buffer);
    tcp_connection_send(conn, data, readable);
    buffer_retrieve(&conn->input_buffer, readable);
}

/* Called when a connection is about to close (handled by server internally). */
static void on_close(struct tcp_connection *conn, void *user_data)
{
    (void)user_data;
    printf("[echo] client disconnected: %s\n", conn->peer_addr);
}

int main(int argc, char *argv[])
{
    int port = 9000;
    if (argc > 1)
        port = atoi(argv[1]);

    printf("=== reactor echo server ===\n");
    printf("port: %d\n\n", port);

    /* Install signal handlers. */
    signal(SIGINT,  signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGPIPE, SIG_IGN);  /* ignore SIGPIPE from broken connections */

    /* Create event loop. */
    g_loop = event_loop_create();
    if (!g_loop) {
        fprintf(stderr, "failed to create event loop\n");
        return 1;
    }

    /* Create and configure the TCP server. */
    struct tcp_server *server = tcp_server_create(g_loop, port);
    if (!server) {
        fprintf(stderr, "failed to create tcp server on port %d\n", port);
        event_loop_destroy(g_loop);
        return 1;
    }

    tcp_server_set_connection_callback(server, on_connection);
    tcp_server_set_message_callback(server, on_message);
    tcp_server_set_close_callback(server, on_close);

    if (tcp_server_start(server) < 0) {
        fprintf(stderr, "failed to start tcp server\n");
        tcp_server_destroy(server);
        event_loop_destroy(g_loop);
        return 1;
    }

    /* Run the event loop (blocks until stopped). */
    event_loop_run(g_loop);

    /* Clean up. */
    printf("[echo] shutting down...\n");
    tcp_server_destroy(server);
    event_loop_destroy(g_loop);

    printf("=== echo server stopped ===\n");
    return 0;
}
