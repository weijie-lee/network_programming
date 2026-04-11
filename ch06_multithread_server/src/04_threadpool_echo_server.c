/*
 * 04_threadpool_echo_server.c - Echo server using a thread pool
 *
 * Demonstrates:
 *   - Main thread accepts connections and submits them to a thread pool
 *   - Worker function handles the echo loop for each client
 *   - Thread-safe client list for tracking/broadcasting
 *   - Graceful shutdown on SIGINT
 *
 * Usage: ./04_threadpool_echo_server [port]
 * Default port: 9000
 *
 * Compile: gcc -Wall -Wextra -g -o 04_threadpool_echo_server \
 *          04_threadpool_echo_server.c thread_pool.c -I../include -lpthread
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "thread_pool.h"

#define DEFAULT_PORT     9000
#define MAX_CLIENTS      64
#define BUFFER_SIZE      1024
#define POOL_THREADS     4
#define POOL_QUEUE_SIZE  32

/* Global flag for clean shutdown */
static volatile sig_atomic_t g_running = 1;

/* Thread-safe client list */
typedef struct {
    int  fds[MAX_CLIENTS];
    int  count;
    pthread_mutex_t mutex;
} client_list_t;

static client_list_t g_clients = {
    .count = 0,
    .mutex = PTHREAD_MUTEX_INITIALIZER
};

static int g_listen_fd = -1;

/*
 * Signal handler for SIGINT - trigger graceful shutdown
 */
static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
    /* Close listen socket to unblock accept() */
    if (g_listen_fd >= 0) {
        close(g_listen_fd);
        g_listen_fd = -1;
    }
}

/*
 * Add a client fd to the list (thread-safe)
 */
static int client_list_add(int fd)
{
    pthread_mutex_lock(&g_clients.mutex);
    if (g_clients.count >= MAX_CLIENTS) {
        pthread_mutex_unlock(&g_clients.mutex);
        return -1;
    }
    g_clients.fds[g_clients.count++] = fd;
    pthread_mutex_unlock(&g_clients.mutex);
    return 0;
}

/*
 * Remove a client fd from the list (thread-safe)
 */
static void client_list_remove(int fd)
{
    pthread_mutex_lock(&g_clients.mutex);
    for (int i = 0; i < g_clients.count; i++) {
        if (g_clients.fds[i] == fd) {
            /* Swap with last element for O(1) removal */
            g_clients.fds[i] = g_clients.fds[g_clients.count - 1];
            g_clients.count--;
            break;
        }
    }
    pthread_mutex_unlock(&g_clients.mutex);
}

/*
 * Broadcast a message to all connected clients except the sender (thread-safe)
 */
static void client_list_broadcast(int sender_fd, const char *msg, int len)
{
    pthread_mutex_lock(&g_clients.mutex);
    for (int i = 0; i < g_clients.count; i++) {
        if (g_clients.fds[i] != sender_fd) {
            /* Best-effort write; ignore errors for other clients */
            write(g_clients.fds[i], msg, (size_t)len);
        }
    }
    pthread_mutex_unlock(&g_clients.mutex);
}

/*
 * Handle a single client connection (echo loop).
 * This runs in a thread pool worker thread.
 */
static void handle_client(void *arg)
{
    int client_fd = *(int *)arg;
    free(arg);

    char buf[BUFFER_SIZE];
    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);
    getpeername(client_fd, (struct sockaddr *)&addr, &addr_len);

    char ip_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addr.sin_addr, ip_str, sizeof(ip_str));
    int port = ntohs(addr.sin_port);

    printf("[Echo] Client connected: %s:%d (fd=%d)\n", ip_str, port, client_fd);

    /* Add to client list */
    if (client_list_add(client_fd) < 0) {
        const char *msg = "Server full, try again later.\n";
        write(client_fd, msg, strlen(msg));
        close(client_fd);
        return;
    }

    /* Send welcome message */
    snprintf(buf, sizeof(buf), "Welcome! You are client fd=%d. Type messages to echo.\n",
             client_fd);
    write(client_fd, buf, strlen(buf));

    /* Echo loop */
    ssize_t nread;
    while ((nread = read(client_fd, buf, sizeof(buf) - 1)) > 0) {
        buf[nread] = '\0';

        /* Echo back to sender */
        char echo_msg[BUFFER_SIZE + 64];
        int echo_len = snprintf(echo_msg, sizeof(echo_msg), "[echo] %s", buf);
        write(client_fd, echo_msg, (size_t)echo_len);

        /* Broadcast to other clients */
        char bcast_msg[BUFFER_SIZE + 64];
        int bcast_len = snprintf(bcast_msg, sizeof(bcast_msg),
                                 "[fd=%d] %s", client_fd, buf);
        client_list_broadcast(client_fd, bcast_msg, bcast_len);
    }

    printf("[Echo] Client disconnected: %s:%d (fd=%d)\n", ip_str, port, client_fd);

    /* Remove from client list and close */
    client_list_remove(client_fd);
    close(client_fd);
}

/*
 * Create, bind, and listen on a TCP socket
 */
static int create_listen_socket(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    /* Allow port reuse */
    int opt = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(fd);
        return -1;
    }

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port = htons((uint16_t)port),
    };

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }

    if (listen(fd, 128) < 0) {
        perror("listen");
        close(fd);
        return -1;
    }

    return fd;
}

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;
    if (argc > 1) {
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
    }

    /* Install signal handler for graceful shutdown */
    struct sigaction sa = { .sa_handler = sigint_handler };
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);

    /* Create listen socket */
    g_listen_fd = create_listen_socket(port);
    if (g_listen_fd < 0) {
        return EXIT_FAILURE;
    }

    printf("[Echo Server] Listening on port %d (pool: %d threads, queue: %d)\n",
           port, POOL_THREADS, POOL_QUEUE_SIZE);
    printf("[Echo Server] Press Ctrl+C to shutdown.\n\n");

    /* Create thread pool */
    thread_pool_t *pool = thread_pool_create(POOL_THREADS, POOL_QUEUE_SIZE);
    if (!pool) {
        fprintf(stderr, "Failed to create thread pool\n");
        close(g_listen_fd);
        return EXIT_FAILURE;
    }

    /* Main accept loop */
    while (g_running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);

        int client_fd = accept(g_listen_fd, (struct sockaddr *)&client_addr,
                               &client_len);
        if (client_fd < 0) {
            if (errno == EINTR || !g_running) {
                break;  /* Interrupted by signal or shutting down */
            }
            perror("accept");
            continue;
        }

        /* Heap-allocate the fd so the worker thread has its own copy */
        int *fd_ptr = malloc(sizeof(int));
        if (!fd_ptr) {
            perror("malloc");
            close(client_fd);
            continue;
        }
        *fd_ptr = client_fd;

        /* Submit to thread pool */
        if (thread_pool_submit(pool, handle_client, fd_ptr) < 0) {
            fprintf(stderr, "Failed to submit task (pool shutting down?)\n");
            close(client_fd);
            free(fd_ptr);
        }
    }

    printf("\n[Echo Server] Shutting down...\n");

    /* Close all connected clients to unblock worker threads */
    pthread_mutex_lock(&g_clients.mutex);
    for (int i = 0; i < g_clients.count; i++) {
        close(g_clients.fds[i]);
    }
    g_clients.count = 0;
    pthread_mutex_unlock(&g_clients.mutex);

    /* Destroy thread pool (waits for workers to finish) */
    thread_pool_destroy(pool);
    pthread_mutex_destroy(&g_clients.mutex);

    printf("[Echo Server] Bye.\n");
    return 0;
}
