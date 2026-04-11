/*
 * 05_chat_server.c - Thread Pool Chat Room Server
 *
 * Features:
 *   - Client list with nicknames, protected by mutex
 *   - On connect: client sends a nickname as the first message
 *   - Broadcast messages to all other clients with sender name
 *   - Private message support: "/msg <nick> <text>"
 *   - Thread pool handles each connection
 *   - Proper cleanup when client disconnects
 *   - Graceful shutdown on SIGINT
 *
 * Usage: ./05_chat_server [port]
 * Default port: 9001
 *
 * Compile: gcc -Wall -Wextra -g -o 05_chat_server \
 *          05_chat_server.c thread_pool.c -I../include -lpthread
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

#define DEFAULT_PORT      9001
#define MAX_CLIENTS       64
#define BUFFER_SIZE       1024
#define NICK_MAX          32
#define POOL_THREADS      4
#define POOL_QUEUE_SIZE   32

/* Global shutdown flag */
static volatile sig_atomic_t g_running = 1;
static int g_listen_fd = -1;

/* Client info structure */
typedef struct {
    int  fd;
    char nickname[NICK_MAX];
    int  active;  /* 1 if slot is in use */
} client_info_t;

/* Thread-safe client registry */
typedef struct {
    client_info_t clients[MAX_CLIENTS];
    int           count;        /* Number of active clients */
    pthread_mutex_t mutex;
} client_registry_t;

static client_registry_t g_registry = {
    .count = 0,
    .mutex = PTHREAD_MUTEX_INITIALIZER
};

/* Signal handler */
static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
    if (g_listen_fd >= 0) {
        close(g_listen_fd);
        g_listen_fd = -1;
    }
}

/*
 * Add a client to the registry. Returns the slot index or -1 if full.
 */
static int registry_add(int fd, const char *nickname)
{
    pthread_mutex_lock(&g_registry.mutex);
    if (g_registry.count >= MAX_CLIENTS) {
        pthread_mutex_unlock(&g_registry.mutex);
        return -1;
    }

    /* Find an empty slot */
    int slot = -1;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!g_registry.clients[i].active) {
            slot = i;
            break;
        }
    }

    if (slot < 0) {
        pthread_mutex_unlock(&g_registry.mutex);
        return -1;
    }

    g_registry.clients[slot].fd = fd;
    strncpy(g_registry.clients[slot].nickname, nickname, NICK_MAX - 1);
    g_registry.clients[slot].nickname[NICK_MAX - 1] = '\0';
    g_registry.clients[slot].active = 1;
    g_registry.count++;

    pthread_mutex_unlock(&g_registry.mutex);
    return slot;
}

/*
 * Remove a client from the registry by fd.
 */
static void registry_remove(int fd)
{
    pthread_mutex_lock(&g_registry.mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_registry.clients[i].active && g_registry.clients[i].fd == fd) {
            g_registry.clients[i].active = 0;
            g_registry.clients[i].fd = -1;
            g_registry.clients[i].nickname[0] = '\0';
            g_registry.count--;
            break;
        }
    }
    pthread_mutex_unlock(&g_registry.mutex);
}

/*
 * Broadcast a message to all active clients except sender_fd.
 */
static void registry_broadcast(int sender_fd, const char *msg, int len)
{
    pthread_mutex_lock(&g_registry.mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_registry.clients[i].active && g_registry.clients[i].fd != sender_fd) {
            write(g_registry.clients[i].fd, msg, (size_t)len);
        }
    }
    pthread_mutex_unlock(&g_registry.mutex);
}

/*
 * Send a private message to a specific nickname.
 * Returns 0 on success, -1 if nickname not found.
 */
static int registry_private_msg(int sender_fd, const char *sender_nick,
                                const char *target_nick, const char *text)
{
    char msg[BUFFER_SIZE + NICK_MAX * 2 + 32];
    int len = snprintf(msg, sizeof(msg), "[PM from %s] %s\n", sender_nick, text);

    int found = 0;
    pthread_mutex_lock(&g_registry.mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_registry.clients[i].active &&
            g_registry.clients[i].fd != sender_fd &&
            strcmp(g_registry.clients[i].nickname, target_nick) == 0) {
            write(g_registry.clients[i].fd, msg, (size_t)len);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_registry.mutex);

    return found ? 0 : -1;
}

/*
 * Get the nickname for a given fd. Returns empty string if not found.
 */
static void registry_get_nick(int fd, char *nick_out, int nick_out_size)
{
    nick_out[0] = '\0';
    pthread_mutex_lock(&g_registry.mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_registry.clients[i].active && g_registry.clients[i].fd == fd) {
            strncpy(nick_out, g_registry.clients[i].nickname, (size_t)(nick_out_size - 1));
            nick_out[nick_out_size - 1] = '\0';
            break;
        }
    }
    pthread_mutex_unlock(&g_registry.mutex);
}

/*
 * Read a line from fd into buf. Returns number of bytes read (excluding newline),
 * or -1 on error/disconnect. Simple byte-by-byte reader for protocol simplicity.
 */
static ssize_t read_line(int fd, char *buf, size_t maxlen)
{
    size_t i = 0;
    char c;
    while (i < maxlen - 1) {
        ssize_t n = read(fd, &c, 1);
        if (n <= 0) {
            return (i > 0) ? (ssize_t)i : -1;
        }
        if (c == '\n') {
            break;
        }
        if (c != '\r') {
            buf[i++] = c;
        }
    }
    buf[i] = '\0';
    return (ssize_t)i;
}

/*
 * Handle a single chat client connection.
 * Protocol:
 *   1. Client sends nickname as the first line
 *   2. Subsequent lines are chat messages
 *   3. Lines starting with "/msg <nick> <text>" are private messages
 */
static void handle_chat_client(void *arg)
{
    int client_fd = *(int *)arg;
    free(arg);

    char buf[BUFFER_SIZE];
    char nickname[NICK_MAX];

    /* Step 1: Prompt for nickname */
    const char *prompt = "Enter your nickname: ";
    write(client_fd, prompt, strlen(prompt));

    ssize_t nread = read_line(client_fd, nickname, sizeof(nickname));
    if (nread <= 0) {
        close(client_fd);
        return;
    }

    /* Trim and validate nickname */
    if (strlen(nickname) == 0) {
        const char *err = "Invalid nickname. Disconnecting.\n";
        write(client_fd, err, strlen(err));
        close(client_fd);
        return;
    }

    /* Register client */
    int slot = registry_add(client_fd, nickname);
    if (slot < 0) {
        const char *err = "Chat room is full. Try again later.\n";
        write(client_fd, err, strlen(err));
        close(client_fd);
        return;
    }

    printf("[Chat] %s joined (fd=%d)\n", nickname, client_fd);

    /* Announce to other clients */
    char announce[BUFFER_SIZE];
    int alen = snprintf(announce, sizeof(announce),
                        "*** %s has joined the chat ***\n", nickname);
    registry_broadcast(client_fd, announce, alen);

    /* Welcome message to the client */
    snprintf(buf, sizeof(buf),
             "Welcome, %s! Type messages to chat. Use /msg <nick> <text> for PM.\n",
             nickname);
    write(client_fd, buf, strlen(buf));

    /* Chat loop */
    while ((nread = read_line(client_fd, buf, sizeof(buf))) > 0) {
        /* Check for /msg command */
        if (strncmp(buf, "/msg ", 5) == 0) {
            /* Parse: /msg <nick> <text> */
            char *rest = buf + 5;
            char *space = strchr(rest, ' ');
            if (space) {
                *space = '\0';
                char *target_nick = rest;
                char *text = space + 1;

                if (registry_private_msg(client_fd, nickname, target_nick, text) < 0) {
                    snprintf(announce, sizeof(announce),
                             "User '%s' not found.\n", target_nick);
                    write(client_fd, announce, strlen(announce));
                } else {
                    /* Confirm to sender */
                    snprintf(announce, sizeof(announce),
                             "[PM to %s] %s\n", target_nick, text);
                    write(client_fd, announce, strlen(announce));
                }
            } else {
                const char *usage = "Usage: /msg <nickname> <message>\n";
                write(client_fd, usage, strlen(usage));
            }
        } else {
            /* Broadcast message to all other clients */
            char msg[BUFFER_SIZE + NICK_MAX + 8];
            int mlen = snprintf(msg, sizeof(msg), "[%s] %s\n", nickname, buf);
            registry_broadcast(client_fd, msg, mlen);
        }
    }

    /* Client disconnected */
    printf("[Chat] %s left (fd=%d)\n", nickname, client_fd);

    /* Announce departure */
    alen = snprintf(announce, sizeof(announce),
                    "*** %s has left the chat ***\n", nickname);
    registry_broadcast(client_fd, announce, alen);

    /* Cleanup */
    registry_remove(client_fd);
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

    /* Signal handler for graceful shutdown */
    struct sigaction sa = { .sa_handler = sigint_handler };
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);

    /* Create listen socket */
    g_listen_fd = create_listen_socket(port);
    if (g_listen_fd < 0) {
        return EXIT_FAILURE;
    }

    printf("[Chat Server] Listening on port %d\n", port);
    printf("[Chat Server] Press Ctrl+C to shutdown.\n\n");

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
                break;
            }
            perror("accept");
            continue;
        }

        char ip_str[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, ip_str, sizeof(ip_str));
        printf("[Chat Server] New connection from %s:%d\n",
               ip_str, ntohs(client_addr.sin_port));

        /* Heap-allocate fd for the worker */
        int *fd_ptr = malloc(sizeof(int));
        if (!fd_ptr) {
            perror("malloc");
            close(client_fd);
            continue;
        }
        *fd_ptr = client_fd;

        if (thread_pool_submit(pool, handle_chat_client, fd_ptr) < 0) {
            fprintf(stderr, "Failed to submit chat task\n");
            close(client_fd);
            free(fd_ptr);
        }
    }

    printf("\n[Chat Server] Shutting down...\n");

    /* Close all connected clients */
    pthread_mutex_lock(&g_registry.mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_registry.clients[i].active) {
            close(g_registry.clients[i].fd);
            g_registry.clients[i].active = 0;
        }
    }
    g_registry.count = 0;
    pthread_mutex_unlock(&g_registry.mutex);

    /* Destroy thread pool */
    thread_pool_destroy(pool);
    pthread_mutex_destroy(&g_registry.mutex);

    printf("[Chat Server] Bye.\n");
    return 0;
}
