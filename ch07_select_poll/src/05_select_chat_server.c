/*
 * 05_select_chat_server.c - Select-based multi-user chat room server
 *
 * Features:
 *   - Manages clients with nicknames
 *   - Broadcasts messages to all connected clients
 *   - Handles join/leave notifications
 *   - Supports "/who" command to list connected users
 *   - Supports "/nick <name>" to change nickname
 *   - Supports "/quit" to disconnect
 *   - Demonstrates select() for monitoring multiple fds
 *
 * Usage: ./05_select_chat_server [port]
 *        Default port: 9002
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <ctype.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>

#define DEFAULT_PORT  9002
#define MAX_CLIENTS   (FD_SETSIZE - 1)
#define BUF_SIZE      1024
#define NICK_SIZE     32
#define MSG_SIZE      (BUF_SIZE + NICK_SIZE + 16)

/* Client information structure */
struct client {
    int  fd;
    char nick[NICK_SIZE];
    char ip[INET_ADDRSTRLEN];
    int  port;
};

static struct client clients[MAX_CLIENTS];
static int client_count = 0;
static volatile sig_atomic_t g_running = 1;

static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* Find a client by file descriptor; returns index or -1 */
static int find_client(int fd)
{
    for (int i = 0; i < client_count; i++) {
        if (clients[i].fd == fd) {
            return i;
        }
    }
    return -1;
}

/* Add a new client to the client list */
static int add_client(int fd, const char *ip, int port)
{
    if (client_count >= MAX_CLIENTS) {
        return -1;
    }
    clients[client_count].fd = fd;
    snprintf(clients[client_count].nick, NICK_SIZE, "user%d", fd);
    strncpy(clients[client_count].ip, ip, INET_ADDRSTRLEN - 1);
    clients[client_count].ip[INET_ADDRSTRLEN - 1] = '\0';
    clients[client_count].port = port;
    client_count++;
    return 0;
}

/* Remove a client by index (swap with last) */
static void remove_client(int index)
{
    if (index < 0 || index >= client_count) return;
    client_count--;
    if (index != client_count) {
        clients[index] = clients[client_count];
    }
}

/* Send a message to a single client */
static void send_to_client(int fd, const char *msg)
{
    size_t len = strlen(msg);
    size_t sent = 0;
    while (sent < len) {
        ssize_t w = write(fd, msg + sent, len - sent);
        if (w == -1) {
            if (errno == EINTR) continue;
            break;
        }
        sent += (size_t)w;
    }
}

/* Broadcast a message to all clients except the sender (-1 for all) */
static void broadcast(const char *msg, int except_fd)
{
    for (int i = 0; i < client_count; i++) {
        if (clients[i].fd != except_fd) {
            send_to_client(clients[i].fd, msg);
        }
    }
}

/* Send the list of connected users to a single client */
static void send_user_list(int fd)
{
    char msg[MSG_SIZE];
    snprintf(msg, sizeof(msg), "--- Connected users (%d) ---\n", client_count);
    send_to_client(fd, msg);

    for (int i = 0; i < client_count; i++) {
        snprintf(msg, sizeof(msg), "  [%s] (%s:%d)\n",
                 clients[i].nick, clients[i].ip, clients[i].port);
        send_to_client(fd, msg);
    }

    send_to_client(fd, "--- End of list ---\n");
}

/* Strip trailing whitespace (newline, carriage return, spaces) */
static void strip_trailing(char *s)
{
    int len = (int)strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' ||
                        s[len - 1] == ' ')) {
        s[--len] = '\0';
    }
}

/* Create, bind, and listen on a TCP socket */
static int create_listen_socket(int port)
{
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd == -1) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        perror("setsockopt SO_REUSEADDR");
        close(listen_fd);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        close(listen_fd);
        return -1;
    }

    if (listen(listen_fd, 128) == -1) {
        perror("listen");
        close(listen_fd);
        return -1;
    }

    return listen_fd;
}

/* Handle a command from a client (messages starting with '/') */
static int handle_command(int client_idx, char *cmd)
{
    int fd = clients[client_idx].fd;

    if (strcmp(cmd, "/who") == 0) {
        send_user_list(fd);
        return 0;
    }

    if (strcmp(cmd, "/quit") == 0) {
        send_to_client(fd, "Goodbye!\n");
        return -1;  /* Signal caller to disconnect this client */
    }

    if (strncmp(cmd, "/nick ", 6) == 0) {
        char *new_nick = cmd + 6;

        /* Skip leading spaces */
        while (*new_nick == ' ') new_nick++;

        if (strlen(new_nick) == 0 || strlen(new_nick) >= NICK_SIZE) {
            send_to_client(fd, "Invalid nickname. Must be 1-31 characters.\n");
            return 0;
        }

        char msg[MSG_SIZE];
        snprintf(msg, sizeof(msg), "*** %s is now known as %s ***\n",
                 clients[client_idx].nick, new_nick);

        strncpy(clients[client_idx].nick, new_nick, NICK_SIZE - 1);
        clients[client_idx].nick[NICK_SIZE - 1] = '\0';

        broadcast(msg, -1);    /* Notify everyone including the changer */
        printf("[CHAT] %s", msg);
        return 0;
    }

    /* Unknown command */
    char msg[MSG_SIZE];
    snprintf(msg, sizeof(msg),
             "Unknown command: %s\nAvailable: /who, /nick <name>, /quit\n",
             cmd);
    send_to_client(fd, msg);
    return 0;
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

    /* Install signal handlers */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = create_listen_socket(port);
    if (listen_fd == -1) {
        return EXIT_FAILURE;
    }

    printf("[CHAT] Chat server listening on port %d\n", port);
    printf("[CHAT] Commands: /who, /nick <name>, /quit\n");
    printf("[CHAT] Press Ctrl+C to stop.\n\n");

    fd_set master_set;
    FD_ZERO(&master_set);
    FD_SET(listen_fd, &master_set);
    int max_fd = listen_fd;

    while (g_running) {
        fd_set read_set = master_set;

        struct timeval tv;
        tv.tv_sec = 1;
        tv.tv_usec = 0;

        int ready = select(max_fd + 1, &read_set, NULL, NULL, &tv);

        if (ready == -1) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        if (ready == 0) {
            continue;
        }

        for (int fd = 0; fd <= max_fd && ready > 0; fd++) {
            if (!FD_ISSET(fd, &read_set)) {
                continue;
            }
            ready--;

            if (fd == listen_fd) {
                /* === New connection === */
                struct sockaddr_in client_addr;
                socklen_t addr_len = sizeof(client_addr);
                int client_fd = accept(listen_fd,
                                       (struct sockaddr *)&client_addr,
                                       &addr_len);

                if (client_fd == -1) {
                    if (errno == EINTR) continue;
                    perror("accept");
                    continue;
                }

                if (client_fd >= FD_SETSIZE) {
                    fprintf(stderr, "[CHAT] fd %d >= FD_SETSIZE, rejecting.\n",
                            client_fd);
                    close(client_fd);
                    continue;
                }

                char client_ip[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &client_addr.sin_addr,
                          client_ip, sizeof(client_ip));
                int client_port = ntohs(client_addr.sin_port);

                if (add_client(client_fd, client_ip, client_port) == -1) {
                    const char *full_msg = "Server is full. Try again later.\n";
                    write(client_fd, full_msg, strlen(full_msg));
                    close(client_fd);
                    continue;
                }

                FD_SET(client_fd, &master_set);
                if (client_fd > max_fd) {
                    max_fd = client_fd;
                }

                int idx = find_client(client_fd);
                char msg[MSG_SIZE];

                /* Welcome the new user */
                snprintf(msg, sizeof(msg),
                         "Welcome to the chat room, %s!\n"
                         "Commands: /who, /nick <name>, /quit\n",
                         clients[idx].nick);
                send_to_client(client_fd, msg);

                /* Announce to others */
                snprintf(msg, sizeof(msg),
                         "*** %s has joined the chat (%d users online) ***\n",
                         clients[idx].nick, client_count);
                broadcast(msg, client_fd);

                printf("[CHAT] %s (%s:%d) joined. Users online: %d\n",
                       clients[idx].nick, client_ip, client_port,
                       client_count);

            } else {
                /* === Client data === */
                char buf[BUF_SIZE];
                ssize_t n = read(fd, buf, sizeof(buf) - 1);

                int idx = find_client(fd);
                if (idx == -1) {
                    /* Stale fd, clean up */
                    close(fd);
                    FD_CLR(fd, &master_set);
                    continue;
                }

                if (n <= 0) {
                    /* Client disconnected */
                    char msg[MSG_SIZE];
                    snprintf(msg, sizeof(msg),
                             "*** %s has left the chat (%d users online) ***\n",
                             clients[idx].nick, client_count - 1);

                    printf("[CHAT] %s disconnected. Users online: %d\n",
                           clients[idx].nick, client_count - 1);

                    close(fd);
                    FD_CLR(fd, &master_set);
                    remove_client(idx);

                    broadcast(msg, -1);

                    /* Recalculate max_fd */
                    if (fd == max_fd) {
                        while (max_fd > listen_fd &&
                               !FD_ISSET(max_fd, &master_set)) {
                            max_fd--;
                        }
                    }
                    continue;
                }

                buf[n] = '\0';
                strip_trailing(buf);

                if (strlen(buf) == 0) {
                    continue;
                }

                /* Check if it's a command */
                if (buf[0] == '/') {
                    int ret = handle_command(idx, buf);
                    if (ret == -1) {
                        /* /quit command */
                        char msg[MSG_SIZE];
                        snprintf(msg, sizeof(msg),
                                 "*** %s has left the chat (%d users online) ***\n",
                                 clients[idx].nick, client_count - 1);

                        printf("[CHAT] %s quit. Users online: %d\n",
                               clients[idx].nick, client_count - 1);

                        close(fd);
                        FD_CLR(fd, &master_set);
                        remove_client(idx);
                        broadcast(msg, -1);

                        if (fd == max_fd) {
                            while (max_fd > listen_fd &&
                                   !FD_ISSET(max_fd, &master_set)) {
                                max_fd--;
                            }
                        }
                    }
                    continue;
                }

                /* Regular message: broadcast to all others */
                char msg[MSG_SIZE];
                snprintf(msg, sizeof(msg), "[%s]: %s\n",
                         clients[idx].nick, buf);
                broadcast(msg, fd);

                printf("[CHAT] %s: %s\n", clients[idx].nick, buf);
            }
        }
    }

    /* Cleanup */
    printf("\n[CHAT] Shutting down chat server...\n");
    broadcast("*** Server is shutting down ***\n", -1);

    for (int i = 0; i < client_count; i++) {
        close(clients[i].fd);
    }
    close(listen_fd);

    printf("[CHAT] Chat server stopped.\n");
    return 0;
}
