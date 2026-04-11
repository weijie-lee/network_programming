/*
 * 06_chat_client.c - Chat client using select() to monitor stdin and socket
 *
 * Uses select() to simultaneously wait for:
 *   1. User input on stdin -> send to server
 *   2. Server messages on socket -> display to user
 *
 * Usage: ./06_chat_client [server_ip] [port]
 *        Default: 127.0.0.1:9002
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>

#define DEFAULT_HOST  "127.0.0.1"
#define DEFAULT_PORT  9002
#define BUF_SIZE      1024

static volatile sig_atomic_t g_running = 1;

static void sigint_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* Connect to the chat server; returns socket fd or -1 on failure */
static int connect_to_server(const char *host, int port)
{
    int sock_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd == -1) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);

    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid address: %s\n", host);
        close(sock_fd);
        return -1;
    }

    printf("[CLIENT] Connecting to %s:%d...\n", host, port);

    if (connect(sock_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("connect");
        close(sock_fd);
        return -1;
    }

    printf("[CLIENT] Connected!\n\n");
    return sock_fd;
}

int main(int argc, char *argv[])
{
    const char *host = DEFAULT_HOST;
    int port = DEFAULT_PORT;

    if (argc > 1) host = argv[1];
    if (argc > 2) {
        port = atoi(argv[2]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[2]);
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

    int sock_fd = connect_to_server(host, port);
    if (sock_fd == -1) {
        return EXIT_FAILURE;
    }

    printf("Type messages and press Enter to send.\n");
    printf("Commands: /who, /nick <name>, /quit\n");
    printf("Press Ctrl+C or type /quit to exit.\n\n");

    /* Determine the highest fd for select */
    int max_fd = (sock_fd > STDIN_FILENO) ? sock_fd : STDIN_FILENO;

    while (g_running) {
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(STDIN_FILENO, &read_set);
        FD_SET(sock_fd, &read_set);

        /* Timeout for periodic g_running checks */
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

        /* Check for data from the server */
        if (FD_ISSET(sock_fd, &read_set)) {
            char buf[BUF_SIZE];
            ssize_t n = read(sock_fd, buf, sizeof(buf) - 1);

            if (n <= 0) {
                if (n == 0) {
                    printf("\n[CLIENT] Server closed the connection.\n");
                } else {
                    perror("read from server");
                }
                break;
            }

            buf[n] = '\0';
            /* Print server message directly (already formatted) */
            printf("%s", buf);
            fflush(stdout);
        }

        /* Check for user input on stdin */
        if (FD_ISSET(STDIN_FILENO, &read_set)) {
            char buf[BUF_SIZE];
            ssize_t n = read(STDIN_FILENO, buf, sizeof(buf) - 1);

            if (n <= 0) {
                if (n == 0) {
                    printf("\n[CLIENT] EOF on stdin, disconnecting.\n");
                }
                break;
            }

            buf[n] = '\0';

            /* Check for /quit before sending */
            if (strncmp(buf, "/quit", 5) == 0) {
                write(sock_fd, buf, (size_t)n);
                printf("[CLIENT] Disconnecting...\n");
                break;
            }

            /* Send the user's input to the server */
            ssize_t total = 0;
            while (total < n) {
                ssize_t w = write(sock_fd, buf + total, (size_t)(n - total));
                if (w == -1) {
                    if (errno == EINTR) continue;
                    perror("write to server");
                    g_running = 0;
                    break;
                }
                total += w;
            }
        }
    }

    close(sock_fd);
    printf("[CLIENT] Disconnected.\n");
    return 0;
}
